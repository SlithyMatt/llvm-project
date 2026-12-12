//===-- R88InstructionSelector.cpp - Rocket88 instruction selection -------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Each generic instruction becomes one of R88Pseudos.td's. A constant
// operand is folded into the instruction where one can take it, a frame
// index or a global with a constant offset into the address of a load or
// store, and a comparison used only by a branch into the branch.
//
//===----------------------------------------------------------------------===//

#include "R88.h"
#include "R88RegisterBankInfo.h"
#include "R88Subtarget.h"
#include "R88TargetMachine.h"
#include "llvm/CodeGen/GlobalISel/GenericMachineInstrs.h"
#include "llvm/CodeGen/GlobalISel/InstructionSelector.h"
#include "llvm/CodeGen/GlobalISel/Utils.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/IR/InstrTypes.h"

#define DEBUG_TYPE "r88-isel"

using namespace llvm;
using namespace TargetOpcode;

namespace {

class R88InstructionSelector : public InstructionSelector {
  const R88InstrInfo &TII;
  const R88RegisterInfo &TRI;
  const R88RegisterBankInfo &RBI;
  MachineRegisterInfo *MRI = nullptr;

public:
  R88InstructionSelector(const R88Subtarget &STI,
                         const R88RegisterBankInfo &RBI)
      : TII(*STI.getInstrInfo()), TRI(*STI.getRegisterInfo()), RBI(RBI) {}

  bool select(MachineInstr &I) override;
  void setupGeneratedPerFunctionState(MachineFunction &) override {}
  static const char *getName() { return DEBUG_TYPE; }

private:
  const TargetRegisterClass *classFor(Register R) const;
  bool constrain(Register R) const;
  bool constrainAll(MachineInstr &I) const;
  std::optional<int64_t> constantOf(Register R) const;
  bool normalizeZeroCompare(Register &A, Register &B,
                            CmpInst::Predicate Pred) const;
  MachineInstrBuilder build(MachineInstr &I, unsigned Opc) const {
    return BuildMI(*I.getParent(), I, I.getDebugLoc(), TII.get(Opc));
  }
  bool finish(MachineInstrBuilder MIB, MachineInstr &I) const;

  bool selectBinary(MachineInstr &I, unsigned Op8, unsigned Op8i,
                    unsigned Op16, unsigned Op16i) const;
  bool selectExt(MachineInstr &I) const;
  bool selectTrunc(MachineInstr &I) const;
  bool selectMemory(MachineInstr &I) const;
  bool selectBrCond(MachineInstr &I) const;
  bool fixedAddress(Register R, const GlobalValue *&GV, int64_t &Off) const;
  bool selectInlineAsm(MachineInstr &I) const;
};

} // namespace

const TargetRegisterClass *
R88InstructionSelector::classFor(Register R) const {
  if (const TargetRegisterClass *RC = MRI->getRegClassOrNull(R))
    return RC;
  LLT Ty = MRI->getType(R);
  return Ty.getSizeInBits() <= 8 ? &R88::Imag8RegClass : &R88::Imag16RegClass;
}

bool R88InstructionSelector::constrain(Register R) const {
  if (!R.isVirtual())
    return true;
  return RBI.constrainGenericRegister(R, *classFor(R), *MRI);
}

bool R88InstructionSelector::constrainAll(MachineInstr &I) const {
  for (MachineOperand &MO : I.operands())
    if (MO.isReg() && MO.getReg().isVirtual() && !constrain(MO.getReg()))
      return false;
  return true;
}

std::optional<int64_t> R88InstructionSelector::constantOf(Register R) const {
  if (auto V = getIConstantVRegValWithLookThrough(R, *MRI))
    return V->Value.getSExtValue();
  return std::nullopt;
}

bool R88InstructionSelector::normalizeZeroCompare(Register &A, Register &B,
                                                  CmpInst::Predicate Pred) const {
  if (Pred != CmpInst::ICMP_EQ && Pred != CmpInst::ICMP_NE)
    return false;
  std::optional<int64_t> ConstantA = constantOf(A);
  std::optional<int64_t> ConstantB = constantOf(B);
  bool ZeroA = ConstantA && *ConstantA == 0;
  bool ZeroB = ConstantB && *ConstantB == 0;
  if (!ZeroA && !ZeroB)
    return false;
  if (!ZeroB)
    std::swap(A, B);
  return true;
}

bool R88InstructionSelector::finish(MachineInstrBuilder MIB,
                                    MachineInstr &I) const {
  I.eraseFromParent();
  return constrainAll(*MIB);
}

static bool isWide(const MachineRegisterInfo &MRI, Register R) {
  return MRI.getType(R).getSizeInBits() > 8;
}

bool R88InstructionSelector::selectBinary(MachineInstr &I, unsigned Op8,
                                          unsigned Op8i, unsigned Op16,
                                          unsigned Op16i) const {
  Register D = I.getOperand(0).getReg();
  Register A = I.getOperand(1).getReg();
  Register B = I.getOperand(2).getReg();
  bool Wide = isWide(*MRI, D);
  if (std::optional<int64_t> C = constantOf(B))
    return finish(build(I, Wide ? Op16i : Op8i).addDef(D).addUse(A).addImm(*C),
                  I);
  return finish(build(I, Wide ? Op16 : Op8).addDef(D).addUse(A).addUse(B), I);
}

bool R88InstructionSelector::selectExt(MachineInstr &I) const {
  Register D = I.getOperand(0).getReg();
  Register S = I.getOperand(1).getReg();
  unsigned DBits = MRI->getType(D).getSizeInBits();
  unsigned SBits = MRI->getType(S).getSizeInBits();
  bool Signed = I.getOpcode() == G_SEXT;
  // s1 is 0 or 1: as a signed byte, 0 or -1
  if (SBits == 1 && Signed) {
    Register Zero = MRI->createVirtualRegister(&R88::Imag8RegClass);
    build(I, R88::LDI8).addDef(Zero).addImm(0);
    Register Byte = DBits == 8 ? D : MRI->createVirtualRegister(&R88::Imag8RegClass);
    auto Neg = build(I, R88::SUB8).addDef(Byte).addUse(Zero).addUse(S);
    constrainAll(*Neg);
    if (DBits == 8) {
      I.eraseFromParent();
      return true;
    }
    return finish(build(I, R88::SEXT16).addDef(D).addUse(Byte), I);
  }
  if (DBits == 8) {
    I.setDesc(TII.get(COPY));
    return constrainAll(I);
  }
  return finish(build(I, Signed ? R88::SEXT16 : R88::ZEXT16).addDef(D).addUse(S),
                I);
}

bool R88InstructionSelector::selectTrunc(MachineInstr &I) const {
  Register D = I.getOperand(0).getReg();
  Register S = I.getOperand(1).getReg();
  unsigned DBits = MRI->getType(D).getSizeInBits();
  Register Low = S;
  if (isWide(*MRI, S)) {
    Low = DBits == 8 ? D : MRI->createVirtualRegister(&R88::Imag8RegClass);
    auto C = build(I, COPY).addDef(Low).addUse(S, RegState::NoFlags, R88::sub_lo);
    if (!constrainAll(*C))
      return false;
  }
  if (DBits == 1)
    return finish(build(I, R88::AND8i).addDef(D).addUse(Low).addImm(1), I);
  I.eraseFromParent();
  return true;
}

// The address of a load or store: a frame index, an absolute address (a
// global or a number), or a pointer, each plus a constant offset
bool R88InstructionSelector::selectMemory(MachineInstr &I) const {
  bool Load = I.getOpcode() == G_LOAD;
  Register V = I.getOperand(0).getReg();
  Register Addr = I.getOperand(1).getReg();
  bool Wide = isWide(*MRI, V);
  int64_t Off = 0;
  MachineInstr *Def = getDefIgnoringCopies(Addr, *MRI);
  if (Def->getOpcode() == G_PTR_ADD) {
    if (std::optional<int64_t> C = constantOf(Def->getOperand(2).getReg())) {
      Off = *C;
      Addr = Def->getOperand(1).getReg();
      Def = getDefIgnoringCopies(Addr, *MRI);
    }
  }
  MachineInstrBuilder MIB;
  auto Start = [&](unsigned L8, unsigned L16, unsigned S8, unsigned S16) {
    MIB = build(I, Load ? (Wide ? L16 : L8) : (Wide ? S16 : S8));
    if (Load)
      MIB.addDef(V);
    else
      MIB.addUse(V);
  };
  if (Def->getOpcode() == G_FRAME_INDEX) {
    Start(R88::LD8F, R88::LD16F, R88::ST8F, R88::ST16F);
    MIB.addFrameIndex(Def->getOperand(1).getIndex()).addImm(Off);
  } else if (Def->getOpcode() == G_GLOBAL_VALUE) {
    Start(R88::LD8A, R88::LD16A, R88::ST8A, R88::ST16A);
    MIB.addGlobalAddress(Def->getOperand(1).getGlobal(),
                         Def->getOperand(1).getOffset() + Off);
  } else if (std::optional<int64_t> C = constantOf(Addr)) {
    Start(R88::LD8A, R88::LD16A, R88::ST8A, R88::ST16A);
    MIB.addImm((*C + Off) & 0xffff);
  } else {
    Start(R88::LD8, R88::LD16, R88::ST8, R88::ST16);
    MIB.addUse(Addr).addImm(Off);
  }
  MIB.cloneMemRefs(I);
  return finish(MIB, I);
}

bool R88InstructionSelector::selectBrCond(MachineInstr &I) const {
  Register C = I.getOperand(0).getReg();
  MachineBasicBlock *Target = I.getOperand(1).getMBB();
  MachineInstr *Def = MRI->getVRegDef(C);
  if (Def && Def->getOpcode() == G_ICMP && MRI->hasOneNonDBGUse(C)) {
    Register A = Def->getOperand(2).getReg();
    Register B = Def->getOperand(3).getReg();
    CmpInst::Predicate Pred =
        CmpInst::Predicate(Def->getOperand(1).getPredicate());
    if (normalizeZeroCompare(A, B, Pred)) {
      unsigned Opc = isWide(*MRI, A) ? R88::BRCC16 : R88::BRCC8;
      return finish(build(I, Opc)
                        .addUse(A)
                        .addImm(0)
                        .addImm(Pred)
                        .addMBB(Target),
                    I);
    }
    unsigned Opc = isWide(*MRI, A) ? R88::BRCC16 : R88::BRCC8;
    return finish(build(I, Opc)
                      .addUse(A)
                      .addUse(B)
                      .addImm(Def->getOperand(1).getPredicate())
                      .addMBB(Target),
                  I);
  }
  return finish(build(I, R88::BRNZ).addUse(C).addMBB(Target), I);
}

// Whether R is a fixed address: GV (or none) plus Off
bool R88InstructionSelector::fixedAddress(Register R, const GlobalValue *&GV,
                                          int64_t &Off) const {
  MachineInstr *D = MRI->getVRegDef(R);
  if (!D)
    return false;
  switch (D->getOpcode()) {
  case G_GLOBAL_VALUE:
    GV = D->getOperand(1).getGlobal();
    Off = D->getOperand(1).getOffset();
    return true;
  case G_CONSTANT:
    GV = nullptr;
    Off = D->getOperand(1).getCImm()->getZExtValue() & 0xffff;
    return true;
  case G_INTTOPTR:
  case COPY:
    return D->getOperand(1).getReg().isVirtual() &&
           fixedAddress(D->getOperand(1).getReg(), GV, Off);
  case G_PTR_ADD: {
    std::optional<int64_t> K = constantOf(D->getOperand(2).getReg());
    if (!K || !fixedAddress(D->getOperand(1).getReg(), GV, Off))
      return false;
    Off += *K;
    if (!GV)
      Off &= 0xffff;
    return true;
  }
  default:
    return false;
  }
}

// Inline asm memory operands (ABI.md 3.5): one at a fixed address becomes
// that address, which instructions take as an absolute operand; any other
// is "(bc)", with its address copied to BC, which the asm clobbers. An asm
// that prints none (an empty one) is left alone.
bool R88InstructionSelector::selectInlineAsm(MachineInstr &I) const {
  const char *Asm = I.getOperand(InlineAsm::MIOp_AsmString).getSymbolName();
  if (!Asm || !*Asm)
    return true;
  Register InBC;
  for (unsigned Idx = InlineAsm::MIOp_FirstOperand; Idx < I.getNumOperands();) {
    const MachineOperand &FlagMO = I.getOperand(Idx);
    if (!FlagMO.isImm())
      break;
    InlineAsm::Flag F(FlagMO.getImm());
    unsigned N = F.getNumOperandRegisters();
    if (F.isMemKind() && N == 1) {
      MachineOperand &MO = I.getOperand(Idx + 1);
      if (MO.isReg() && MO.getReg().isVirtual()) {
        Register R = MO.getReg();
        const GlobalValue *GV = nullptr;
        int64_t Off = 0;
        if (fixedAddress(R, GV, Off)) {
          if (GV)
            MO.ChangeToGA(GV, Off);
          else
            MO.ChangeToImmediate(Off);
        } else {
          if (InBC && InBC != R)
            I.emitInlineAsmError("an asm can have only one memory operand "
                                 "that isn't at a fixed address");
          else
            InBC = R;
          MO.ChangeToRegister(R88::BC, /*isDef=*/false);
        }
      }
    }
    Idx += N + 1;
  }
  if (InBC) {
    BuildMI(*I.getParent(), I, I.getDebugLoc(), TII.get(COPY), R88::BC)
        .addReg(InBC);
    I.addOperand(MachineOperand::CreateReg(R88::BC, /*isDef=*/true,
                                           /*isImp=*/true, /*isKill=*/false,
                                           /*isDead=*/true));
    return constrain(InBC);
  }
  return true;
}

bool R88InstructionSelector::select(MachineInstr &I) {
  MachineFunction &MF = *I.getMF();
  MRI = &MF.getRegInfo();

  if (!isPreISelGenericOpcode(I.getOpcode())) {
    if (I.isCopy() || I.isPHI())
      return constrainAll(I);
    if (I.isInlineAsm())
      return selectInlineAsm(I);
    return true;
  }

  switch (I.getOpcode()) {
  case G_CONSTANT: {
    Register D = I.getOperand(0).getReg();
    const ConstantInt *CI = I.getOperand(1).getCImm();
    int64_t V = CI->getBitWidth() == 1 ? CI->getZExtValue() : CI->getSExtValue();
    unsigned Opc = isWide(*MRI, D) ? R88::LDI16 : R88::LDI8;
    return finish(build(I, Opc).addDef(D).addImm(V), I);
  }
  case G_IMPLICIT_DEF:
    I.setDesc(TII.get(IMPLICIT_DEF));
    return constrainAll(I);
  case G_DYN_STACKALLOC:
    // SP needs no alignment: nothing on R88 does
    return finish(build(I, R88::DYNALLOC)
                      .addDef(I.getOperand(0).getReg())
                      .addUse(I.getOperand(1).getReg()),
                  I);
  case G_STACKSAVE:
    return finish(build(I, R88::STACKSAVE).addDef(I.getOperand(0).getReg()),
                  I);
  case G_STACKRESTORE:
    return finish(build(I, R88::STACKRESTORE).addUse(I.getOperand(0).getReg()),
                  I);
  case G_FRAME_INDEX:
    return finish(build(I, R88::FRAMEADDR)
                      .addDef(I.getOperand(0).getReg())
                      .addFrameIndex(I.getOperand(1).getIndex())
                      .addImm(0),
                  I);
  case G_GLOBAL_VALUE:
    return finish(build(I, R88::LDI16)
                      .addDef(I.getOperand(0).getReg())
                      .addGlobalAddress(I.getOperand(1).getGlobal(),
                                        I.getOperand(1).getOffset()),
                  I);
  case G_BLOCK_ADDR:
    return finish(build(I, R88::LDI16)
                      .addDef(I.getOperand(0).getReg())
                      .addBlockAddress(I.getOperand(1).getBlockAddress()),
                  I);

  case G_ADD:
  case G_PTR_ADD:
    return selectBinary(I, R88::ADD8, R88::ADD8i, R88::ADD16, R88::ADD16i);
  case G_SUB:
    return selectBinary(I, R88::SUB8, R88::SUB8i, R88::SUB16, R88::SUB16i);
  case G_AND:
    return selectBinary(I, R88::AND8, R88::AND8i, R88::AND16, R88::AND16i);
  case G_OR:
    return selectBinary(I, R88::OR8, R88::OR8i, R88::OR16, R88::OR16i);
  case G_XOR:
    return selectBinary(I, R88::XOR8, R88::XOR8i, R88::XOR16, R88::XOR16i);
  case G_SHL:
    return selectBinary(I, R88::SHL8, R88::SHL8i, R88::SHL16, R88::SHL16i);
  case G_LSHR:
    return selectBinary(I, R88::LSHR8, R88::LSHR8i, R88::LSHR16, R88::LSHR16i);
  case G_ASHR:
    return selectBinary(I, R88::ASHR8, R88::ASHR8i, R88::ASHR16, R88::ASHR16i);

  case G_UADDO:
  case G_USUBO:
  case G_UADDE:
  case G_USUBE: {
    unsigned Opc = I.getOpcode() == G_UADDO   ? R88::UADDO16
                   : I.getOpcode() == G_USUBO ? R88::USUBO16
                   : I.getOpcode() == G_UADDE ? R88::UADDE16
                                              : R88::USUBE16;
    auto MIB = build(I, Opc);
    for (MachineOperand &MO : I.operands())
      MIB.add(MO);
    return finish(MIB, I);
  }

  case G_ZEXT:
  case G_SEXT:
  case G_ANYEXT:
    return selectExt(I);
  case G_TRUNC:
    return selectTrunc(I);
  case G_PTRTOINT:
  case G_INTTOPTR:
  case G_FREEZE:
  case G_BITCAST:
    I.setDesc(TII.get(COPY));
    return constrainAll(I);
  case G_MERGE_VALUES:
    return finish(build(I, REG_SEQUENCE)
                      .addDef(I.getOperand(0).getReg())
                      .addUse(I.getOperand(1).getReg())
                      .addImm(R88::sub_lo)
                      .addUse(I.getOperand(2).getReg())
                      .addImm(R88::sub_hi),
                  I);
  case G_UNMERGE_VALUES: {
    Register S = I.getOperand(2).getReg();
    auto Lo = build(I, COPY).addDef(I.getOperand(0).getReg()).addUse(S, RegState::NoFlags, R88::sub_lo);
    auto Hi = build(I, COPY).addDef(I.getOperand(1).getReg()).addUse(S, RegState::NoFlags, R88::sub_hi);
    I.eraseFromParent();
    return constrainAll(*Lo) && constrainAll(*Hi);
  }

  case G_ICMP: {
    Register A = I.getOperand(2).getReg();
    Register B = I.getOperand(3).getReg();
    CmpInst::Predicate Pred =
        CmpInst::Predicate(I.getOperand(1).getPredicate());
    if (normalizeZeroCompare(A, B, Pred)) {
      unsigned Opc = isWide(*MRI, A) ? R88::SETCC16 : R88::SETCC8;
      return finish(build(I, Opc)
                        .addDef(I.getOperand(0).getReg())
                        .addUse(A)
                        .addImm(0)
                        .addImm(Pred),
                    I);
    }
    unsigned Opc = isWide(*MRI, A) ? R88::SETCC16 : R88::SETCC8;
    return finish(build(I, Opc)
                      .addDef(I.getOperand(0).getReg())
                      .addUse(A)
                      .addUse(B)
                      .addImm(Pred),
                  I);
  }
  case G_SELECT: {
    Register D = I.getOperand(0).getReg();
    unsigned Opc = isWide(*MRI, D) ? R88::SELECT16 : R88::SELECT8;
    return finish(build(I, Opc)
                      .addDef(D)
                      .addUse(I.getOperand(1).getReg())
                      .addUse(I.getOperand(2).getReg())
                      .addUse(I.getOperand(3).getReg()),
                  I);
  }
  case G_BRCOND:
    return selectBrCond(I);
  case G_BR:
    return finish(build(I, R88::BR).addMBB(I.getOperand(0).getMBB()), I);
  case G_BRINDIRECT:
    return finish(build(I, R88::BRIND).addUse(I.getOperand(0).getReg()), I);
  case G_PHI:
    I.setDesc(TII.get(PHI));
    return constrainAll(I);

  case G_LOAD:
  case G_STORE:
    return selectMemory(I);

  default:
    return false;
  }
}

InstructionSelector *
llvm::createR88InstructionSelector(const R88TargetMachine &TM,
                                   const R88Subtarget &STI,
                                   const R88RegisterBankInfo &RBI) {
  return new R88InstructionSelector(STI, RBI);
}
