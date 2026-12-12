//===-- R88AsmPrinter.cpp - Rocket88 assembly output ----------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Code generation leaves only pseudo-instructions (R88Pseudos.td), and this
// expands each into real instructions as it emits them. Values live in the
// pseudo-registers __r0-__r15, which are memory: each operation goes
// through A, and pointers through BC.
//
// A and BC are scratch, except where they hold an argument or a result
// around a call or return. An expansion that needs one of them while it is
// live saves it on the stack first, and allows for the bytes pushed in any
// offset from SP. The flags are never live from one instruction to the
// next.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/R88InstPrinter.h"
#include "MCTargetDesc/R88MCAsmInfo.h"
#include "MCTargetDesc/R88MCTargetDesc.h"
#include "R88.h"
#include "R88FrameLowering.h"
#include "R88InstrInfo.h"
#include "R88MachineFunctionInfo.h"
#include "R88StaticFrame.h"
#include "R88Subtarget.h"
#include "TargetInfo/R88TargetInfo.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/CodeGen/AsmPrinter.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/IR/InstrTypes.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstBuilder.h"
#include "llvm/MC/MCSectionELF.h"
#include "llvm/MC/MCStreamer.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/ErrorHandling.h"

using namespace llvm;

#define DEBUG_TYPE "asm-printer"

namespace {

// One byte an instruction can read or write: memory (a pseudo-register
// byte, or an address), a constant, or A, B or C
struct Byte {
  enum Kind { Mem, Imm, RegA, RegB, RegC } K;
  const MCExpr *E = nullptr; // Mem: the address; Imm: the value, if symbolic
  int64_t V = 0;             // Imm: the value, if a number
  int Slot = -1;             // Mem: which pseudo-register byte, if one
};

// Whether two bytes are known to be the same place
static bool same(const Byte &X, const Byte &Y) {
  if (X.K != Y.K)
    return false;
  if (X.K == Byte::Mem)
    return X.Slot >= 0 && X.Slot == Y.Slot;
  return X.K != Byte::Imm;
}

class R88AsmPrinter : public AsmPrinter {
  const R88RegisterInfo *TRI = nullptr;
  const MachineInstr *Cur = nullptr;
  unsigned Pushed = 0; // Bytes the current expansion has pushed
  bool CfaOnFP = false; // The CFA is from the frame pointer, not SP
  MCSymbol *CurrentFrameBase = nullptr;
  struct FrameRecord {
    const Function *Fn;
    MCSymbol *Base;
    uint32_t Size;
    uint32_t Flags;
  };
  SmallVector<FrameRecord, 16> FrameRecords;

public:
  static char ID;
  R88AsmPrinter(TargetMachine &TM, std::unique_ptr<MCStreamer> Streamer)
      : AsmPrinter(TM, std::move(Streamer), ID) {}

  StringRef getPassName() const override { return "Rocket88 Assembly Printer"; }
  bool runOnMachineFunction(MachineFunction &MF) override {
    TRI = MF.getSubtarget<R88Subtarget>().getRegisterInfo();
    const MachineFrameInfo &MFI = MF.getFrameInfo();
    bool Static = R88StaticFrames && !MFI.hasVarSizedObjects();
    uint32_t FrameSize = Static ? MFI.getStackSize() : 0;
    uint32_t Flags = Static ? 1 : 0;
    if (R88StaticFrames) {
      if (Static)
        CurrentFrameBase = OutContext.getOrCreateSymbol(
            getR88FrameSymbolName(MF.getFunction()));
      for (const MachineBasicBlock &MBB : MF)
        for (const MachineInstr &MI : MBB)
          if (MI.getOpcode() == R88::ICALL)
            Flags |= 2;
      if (MF.getFunction().hasFnAttribute("interrupt"))
        Flags |= 4;
    }
    bool Changed = AsmPrinter::runOnMachineFunction(MF);
    if (R88StaticFrames)
      FrameRecords.push_back(
          {&MF.getFunction(), CurrentFrameBase, FrameSize, Flags});
    CurrentFrameBase = nullptr;
    CfaOnFP = false;
    return Changed;
  }
  void emitEndOfAsmFile(Module &M) override;
  void emitInstruction(const MachineInstr *MI) override;
  bool PrintAsmOperand(const MachineInstr *MI, unsigned OpNo,
                       const char *ExtraCode, raw_ostream &O) override;
  bool PrintAsmMemoryOperand(const MachineInstr *MI, unsigned OpNo,
                             const char *ExtraCode, raw_ostream &O) override;

private:
  // Emitting real instructions
  void emit(unsigned Opc);
  void emit(unsigned Opc, const MCExpr *E) {
    EmitToStreamer(*OutStreamer, MCInstBuilder(Opc).addExpr(E));
  }
  void emitImm(unsigned Opc, int64_t V);
  const MCExpr *num(int64_t V) { return MCConstantExpr::create(V, OutContext); }
  const MCExpr *plus(const MCExpr *E, int64_t V) {
    return V ? MCBinaryExpr::createAdd(E, num(V), OutContext) : E;
  }
  const MCExpr *ref(MCSymbol *S) { return MCSymbolRefExpr::create(S, OutContext); }
  MCSymbol *label() { return OutContext.createTempSymbol(); }
  void place(MCSymbol *S) { OutStreamer->emitLabel(S); }

  // Operands
  const MCExpr *symbolOf(const MachineOperand &MO);
  Byte byteOf(const MachineOperand &MO, unsigned I);
  Byte regByte(MCRegister R, unsigned I);
  unsigned width(const MachineOperand &MO) const;

  // A and the bytes
  void loadA(const Byte &B);
  void storeA(const Byte &B);
  void opA(unsigned Base, const Byte &B);

  // Liveness of A and BC after the current instruction, and saving them
  bool isLive(MCRegister R) const;
  void save(bool A, bool BC);
  void restore(bool A, bool BC);
  void adjustCFA(int Bytes);
  struct Scratch {
    R88AsmPrinter &P;
    bool A, BC;
    Scratch(R88AsmPrinter &P, bool NeedA, bool NeedBC)
        : P(P), A(NeedA && P.isLive(R88::A)), BC(NeedBC && P.isLive(R88::BC)) {
      P.save(A, BC);
    }
    ~Scratch() { P.restore(A, BC); }
  };

  // Pieces of expansions
  void pointBC(const MachineOperand &P, int64_t Off);
  void pointBCAtStack(int64_t Off);
  void pointBCAtFP(int64_t Off);
  void keepAroundSP(ArrayRef<const MachineOperand *> Used,
                    function_ref<void()> Body);
  void emitDynamic(const MachineInstr &MI);
  void addToBC(int64_t Off);
  void copy(const MachineOperand &D, const MachineOperand &S);
  bool moveByteDirect(const Byte &D, const Byte &S);
  void moveByte(const Byte &D, const Byte &S);
  void copyPhys(MCRegister D, MCRegister S);
  enum Flag { FZ, FNZ, FC, FNC, FN, FNN }; // FN: S set (minus)
  Flag compare(const MachineOperand &A, const MachineOperand &B,
               CmpInst::Predicate P, bool Wide);
  void branchIf(Flag F, MCSymbol *Target);
  void setFromFlag(Flag F, const MachineOperand &D);
  void shift(const MachineInstr &MI, bool Wide, bool Variable);
  void adjustSP(int64_t N);
  void frameAccess(const MachineInstr &MI);
  void frameAccess(const MachineInstr &MI, const MachineOperand &V);
  void frameAccessBC(const MachineInstr &MI, MCRegister V, bool Load,
                     bool Wide);
};

} // namespace

// The base opcodes of the ALU's operand forms: Op + 0..5 is the _A, _B,
// _C, _I, _M, _IBC form in the generated table's order
static unsigned formOf(unsigned Base, Byte::Kind K) {
  struct Forms {
    unsigned A, B, C, I, M;
  };
  static const std::pair<unsigned, Forms> Table[] = {
      {R88::LDA_I, {R88::LDA_A, R88::LDA_B, R88::LDA_C, R88::LDA_I, R88::LDA_M}},
      {R88::ADD_I, {R88::ADD_A, R88::ADD_B, R88::ADD_C, R88::ADD_I, R88::ADD_M}},
      {R88::ADC_I, {R88::ADC_A, R88::ADC_B, R88::ADC_C, R88::ADC_I, R88::ADC_M}},
      {R88::SUB_I, {R88::SUB_A, R88::SUB_B, R88::SUB_C, R88::SUB_I, R88::SUB_M}},
      {R88::SBC_I, {R88::SBC_A, R88::SBC_B, R88::SBC_C, R88::SBC_I, R88::SBC_M}},
      {R88::AND_I, {R88::AND_A, R88::AND_B, R88::AND_C, R88::AND_I, R88::AND_M}},
      {R88::ORA_I, {R88::ORA_A, R88::ORA_B, R88::ORA_C, R88::ORA_I, R88::ORA_M}},
      {R88::XOR_I, {R88::XOR_A, R88::XOR_B, R88::XOR_C, R88::XOR_I, R88::XOR_M}},
  };
  for (auto &[B, F] : Table) {
    if (B != Base)
      continue;
    switch (K) {
    case Byte::RegA:
      return F.A;
    case Byte::RegB:
      return F.B;
    case Byte::RegC:
      return F.C;
    case Byte::Imm:
      return F.I;
    case Byte::Mem:
      return F.M;
    }
  }
  llvm_unreachable("no such operation");
}

void R88AsmPrinter::emitImm(unsigned Opc, int64_t V) {
  V &= 0xff;
  if (V == 0)
    if (const R88::ZeroForm *Z = R88::getZeroForm(Opc))
      return emit(Z->Zero);
  emit(Opc, num(V));
}

const MCExpr *R88AsmPrinter::symbolOf(const MachineOperand &MO) {
  switch (MO.getType()) {
  case MachineOperand::MO_GlobalAddress:
    return plus(ref(getSymbol(MO.getGlobal())), MO.getOffset());
  case MachineOperand::MO_ExternalSymbol:
    return plus(ref(GetExternalSymbolSymbol(MO.getSymbolName())),
                MO.getOffset());
  case MachineOperand::MO_MachineBasicBlock:
    return ref(MO.getMBB()->getSymbol());
  case MachineOperand::MO_BlockAddress:
    return plus(ref(GetBlockAddressSymbol(MO.getBlockAddress())),
                MO.getOffset());
  case MachineOperand::MO_MCSymbol:
    return ref(MO.getMCSymbol());
  case MachineOperand::MO_Immediate:
    return num(MO.getImm());
  default:
    llvm_unreachable("unexpected operand");
  }
}

// Byte I of register R: a pseudo-register byte is memory at __rN + k
Byte R88AsmPrinter::regByte(MCRegister R, unsigned I) {
  switch (R) {
  case R88::A:
    return {Byte::RegA};
  case R88::B:
    return {Byte::RegB};
  case R88::C:
    return {Byte::RegC};
  case R88::BC:
    return {I ? Byte::RegB : Byte::RegC};
  default:
    break;
  }
  for (unsigned N = 0; N != 16; ++N) {
    MCRegister Pair = R88::R0 + N;
    unsigned K;
    if (R == Pair)
      K = I;
    else if (R == TRI->getSubReg(Pair, R88::sub_lo))
      K = 0;
    else if (R == TRI->getSubReg(Pair, R88::sub_hi))
      K = 1;
    else
      continue;
    MCSymbol *S = OutContext.getOrCreateSymbol("__r" + Twine(N));
    return {Byte::Mem, plus(ref(S), K), 0, int(2 * N + K)};
  }
  report_fatal_error("R88: no byte access to this register");
}

Byte R88AsmPrinter::byteOf(const MachineOperand &MO, unsigned I) {
  if (MO.isReg())
    return regByte(MO.getReg(), I);
  if (MO.isImm())
    return {Byte::Imm, nullptr, (MO.getImm() >> (8 * I)) & 0xff};
  // A symbol: lo() and hi() of its address
  const MCExpr *E = symbolOf(MO);
  unsigned Flags = MO.getTargetFlags();
  bool Hi = Flags == R88II::MO_HI || (Flags != R88II::MO_LO && I == 1);
  return {Byte::Imm,
          MCSpecifierExpr::create(E, Hi ? R88::S_HI : R88::S_LO, OutContext)};
}

unsigned R88AsmPrinter::width(const MachineOperand &MO) const {
  return R88::AnyR16RegClass.contains(MO.getReg()) ? 2 : 1;
}

void R88AsmPrinter::opA(unsigned Base, const Byte &B) {
  unsigned Opc = formOf(Base, B.K);
  if (B.K == Byte::Imm) {
    if (!B.E)
      return emitImm(Opc, B.V);
    return emit(Opc, B.E);
  }
  if (B.K == Byte::Mem)
    return emit(Opc, B.E);
  emit(Opc);
}

void R88AsmPrinter::loadA(const Byte &B) {
  if (B.K == Byte::RegA)
    return;
  opA(R88::LDA_I, B);
}

void R88AsmPrinter::storeA(const Byte &B) {
  switch (B.K) {
  case Byte::Mem:
    return emit(R88::STA_M, B.E);
  case Byte::RegA:
    return;
  case Byte::RegB:
    return emit(R88::LDB_A);
  case Byte::RegC:
    return emit(R88::LDC_A);
  case Byte::Imm:
    llvm_unreachable("store to a constant");
  }
}

// Whether R (or part of it) is read by the current instruction (as an
// implicit operand) or after it before it is written
bool R88AsmPrinter::isLive(MCRegister R) const {
  // What the instruction itself passes on in it: a call's arguments, a
  // return's result
  for (const MachineOperand &MO : Cur->implicit_operands())
    if (MO.isReg() && MO.readsReg() && MO.getReg().isPhysical() &&
        TRI->regsOverlap(MO.getReg(), R))
      return true;
  const MachineBasicBlock &MBB = *Cur->getParent();
  for (MachineBasicBlock::const_iterator I = std::next(Cur->getIterator()),
                                          E = MBB.end();
       I != E; ++I) {
    bool Reads = false, Writes = false;
    for (const MachineOperand &MO : I->operands()) {
      if (MO.isRegMask()) {
        Writes |= MO.clobbersPhysReg(R);
        continue;
      }
      if (!MO.isReg() || !MO.getReg().isPhysical() ||
          !TRI->regsOverlap(MO.getReg(), R))
        continue;
      if (MO.readsReg())
        Reads = true;
      if (MO.isDef() && TRI->isSuperRegisterEq(R, MO.getReg()))
        Writes = true;
    }
    if (Reads)
      return true;
    if (Writes)
      return false;
  }
  for (const MachineBasicBlock *S : MBB.successors())
    for (const auto &LI : S->liveins())
      if (TRI->regsOverlap(LI.PhysReg, R))
        return true;
  return false;
}

// An instruction with no operands. Pushes and pulls, which are all of one
// byte, move SP in the middle of pseudo-instructions
void R88AsmPrinter::emit(unsigned Opc) {
  EmitToStreamer(*OutStreamer, MCInstBuilder(Opc));
  switch (Opc) {
  case R88::PHA:
  case R88::PHB:
  case R88::PHC:
  case R88::PHP:
    return adjustCFA(1);
  case R88::PLA:
  case R88::PLB:
  case R88::PLC:
    return adjustCFA(-1);
  }
}

// Tell the call-frame information that the instruction just emitted moved SP
// down by Bytes, so that the CFA is that much further from it
void R88AsmPrinter::adjustCFA(int Bytes) {
  if (CfaOnFP)
    return;
  if (Bytes && getFunctionCFISectionType(*MF) != CFISection::None)
    OutStreamer->emitCFIAdjustCfaOffset(Bytes);
}

void R88AsmPrinter::save(bool A, bool BC) {
  if (BC) {
    emit(R88::PHB);
    emit(R88::PHC);
    Pushed += 2;
  }
  if (A) {
    emit(R88::PHA);
    Pushed += 1;
  }
}

void R88AsmPrinter::restore(bool A, bool BC) {
  if (A) {
    emit(R88::PLA);
    Pushed -= 1;
  }
  if (BC) {
    emit(R88::PLC);
    emit(R88::PLB);
    Pushed -= 2;
  }
}

// BC += Off (A is scratch for large offsets)
void R88AsmPrinter::addToBC(int64_t Off) {
  Off &= 0xffff;
  if (Off <= 6) {
    for (int64_t I = 0; I != Off; ++I)
      emit(R88::INC_BC);
    return;
  }
  if (Off >= 0xfffa) {
    for (int64_t I = Off; I != 0x10000; ++I)
      emit(R88::DEC_BC);
    return;
  }
  emit(R88::LDA_C);
  emitImm(R88::ADD_I, Off);
  emit(R88::LDC_A);
  emit(R88::LDA_B);
  emitImm(R88::ADC_I, Off >> 8);
  emit(R88::LDB_A);
}

// BC = pointer P + Off
void R88AsmPrinter::pointBC(const MachineOperand &P, int64_t Off) {
  Byte Lo = byteOf(P, 0), Hi = byteOf(P, 1);
  emit(R88::LDB_M, Hi.E);
  emit(R88::LDC_M, Lo.E);
  addToBC(Off);
}

// BC = SP + Off, Off counted from SP as it is between instructions
// BC = the frame pointer, __r15, + Off
void R88AsmPrinter::pointBCAtFP(int64_t Off) {
  emit(R88::LDB_M, regByte(R88::R15, 1).E);
  emit(R88::LDC_M, regByte(R88::R15, 0).E);
  addToBC(Off);
}

void R88AsmPrinter::pointBCAtStack(int64_t Off) {
  emit(R88::LBCS);
  addToBC(Off + Pushed);
}

void R88AsmPrinter::copyPhys(MCRegister D, MCRegister S) {
  // Through the stack: push the source, pull it into the destination
  auto Push = [&](MCRegister R) {
    if (R == R88::BC) {
      emit(R88::PHB);
      emit(R88::PHC);
    } else {
      unsigned X = R == R88::DD ? R88::EXD : R88::EXE;
      emit(X);
      emit(R88::PHB);
      emit(R88::PHC);
      emit(X);
    }
  };
  auto Pull = [&](MCRegister R) {
    if (R == R88::BC) {
      emit(R88::PLC);
      emit(R88::PLB);
    } else {
      unsigned X = R == R88::DD ? R88::EXD : R88::EXE;
      emit(X);
      emit(R88::PLC);
      emit(R88::PLB);
      emit(X);
    }
  };
  Push(S);
  Pull(D);
}

// D = S, for MOV8 and MOV16
void R88AsmPrinter::copy(const MachineOperand &DO, const MachineOperand &SO) {
  MCRegister D = DO.getReg(), S = SO.getReg();
  if (D == S)
    return;
  bool DGR = R88::GR16RegClass.contains(D), SGR = R88::GR16RegClass.contains(S);
  if (DGR && SGR)
    return copyPhys(D, S);
  if (DGR || SGR) {
    // Between BC, DD or EE and a pseudo-register: through BC
    MCRegister P = DGR ? D : S;
    const MachineOperand &M = DGR ? SO : DO;
    unsigned X = P == R88::DD ? R88::EXD : P == R88::EE ? R88::EXE : 0;
    if (X)
      emit(X);
    if (DGR) {
      emit(R88::LDB_M, byteOf(M, 1).E);
      emit(R88::LDC_M, byteOf(M, 0).E);
    } else {
      emit(R88::STB_M, byteOf(M, 1).E);
      emit(R88::STC_M, byteOf(M, 0).E);
    }
    if (X)
      emit(X);
    return;
  }
  // Bytes: through A, unless one side is a register that can be loaded or
  // stored directly
  unsigned N = width(DO);
  for (unsigned I = 0; I != N; ++I) {
    Byte DB = byteOf(DO, I), SB = byteOf(SO, I);
    if (moveByteDirect(DB, SB))
      continue;
    Scratch Sc(*this, true, false);
    loadA(SB);
    storeA(DB);
  }
}

// D = S without going through A, if one instruction (or none) can do it
bool R88AsmPrinter::moveByteDirect(const Byte &D, const Byte &S) {
  if (same(D, S))
    return true;
  if (D.K == Byte::RegA) {
    loadA(S);
    return true;
  }
  if (S.K == Byte::RegA) {
    storeA(D);
    return true;
  }
  bool DR = D.K == Byte::RegB || D.K == Byte::RegC;
  bool SR = S.K == Byte::RegB || S.K == Byte::RegC;
  if (D.K == Byte::Mem && SR) {
    emit(S.K == Byte::RegB ? R88::STB_M : R88::STC_M, D.E);
    return true;
  }
  if (DR) {
    bool ToB = D.K == Byte::RegB;
    if (S.K == Byte::Mem)
      emit(ToB ? R88::LDB_M : R88::LDC_M, S.E);
    else if (S.K == Byte::Imm && S.E)
      emit(ToB ? R88::LDB_I : R88::LDC_I, S.E);
    else if (S.K == Byte::Imm)
      emitImm(ToB ? R88::LDB_I : R88::LDC_I, S.V);
    else
      emit(ToB ? R88::LDB_C : R88::LDC_B);
    return true;
  }
  return false;
}

// D = S, with A as scratch (the caller saves it)
void R88AsmPrinter::moveByte(const Byte &D, const Byte &S) {
  if (moveByteDirect(D, S))
    return;
  loadA(S);
  storeA(D);
}

// Set the flags for cc(A, B), and say which one holds the answer. A and BC
// are scratch.
R88AsmPrinter::Flag R88AsmPrinter::compare(const MachineOperand &A,
                                           const MachineOperand &B,
                                           CmpInst::Predicate P, bool Wide) {
  const MachineOperand *L = &A, *R = &B;
  switch (P) {
  case CmpInst::ICMP_EQ:
  case CmpInst::ICMP_NE:
    if (L->isImm() && L->getImm() == 0 &&
        !(R->isImm() && R->getImm() == 0))
      std::swap(L, R);
    if (!Wide) {
      Byte Left = byteOf(*L, 0);
      loadA(Left);
      if (!(R->isImm() && R->getImm() == 0 && Left.K != Byte::RegA))
        opA(R88::SUB_I, byteOf(*R, 0));
    } else if (R->isImm() && (R->getImm() & 0xffff) == 0) {
      loadA(byteOf(*L, 0));
      opA(R88::ORA_I, byteOf(*L, 1));
    } else {
      // Z only if both bytes are equal
      MCSymbol *Done = label();
      loadA(byteOf(*L, 0));
      opA(R88::XOR_I, byteOf(*R, 0));
      emit(R88::JPNZ_R, ref(Done));
      loadA(byteOf(*L, 1));
      opA(R88::XOR_I, byteOf(*R, 1));
      place(Done);
    }
    return P == CmpInst::ICMP_EQ ? FZ : FNZ;
  default:
    break;
  }
  // a > b is b < a, and a <= b is b >= a
  bool Swap = P == CmpInst::ICMP_UGT || P == CmpInst::ICMP_ULE ||
              P == CmpInst::ICMP_SGT || P == CmpInst::ICMP_SLE;
  if (Swap)
    std::swap(L, R);
  bool Signed = CmpInst::isSigned(P);
  bool Less = P == CmpInst::ICMP_ULT || P == CmpInst::ICMP_SLT ||
              P == CmpInst::ICMP_UGT || P == CmpInst::ICMP_SGT;
  unsigned N = Wide ? 2 : 1;
  // The subtraction's borrow (C) is the unsigned l < r. Signed, l < r is
  // S xor V after it: where V is set, flipping bit 7 of the difference's
  // high byte makes S the answer.
  for (unsigned I = 0; I != N; ++I) {
    loadA(byteOf(*L, I));
    opA(I ? R88::SBC_I : R88::SUB_I, byteOf(*R, I));
  }
  if (!Signed)
    return Less ? FC : FNC;
  MCSymbol *NoOverflow = label();
  emit(R88::JPVC_R, ref(NoOverflow));
  emitImm(R88::XOR_I, 0x80);
  place(NoOverflow);
  return Less ? FN : FNN;
}

// Jump to Target if the flag says so
void R88AsmPrinter::branchIf(Flag F, MCSymbol *Target) {
  switch (F) {
  case FZ:
    return emit(R88::JMPZ_M, ref(Target));
  case FC:
    return emit(R88::JMPC_M, ref(Target));
  case FN:
    return emit(R88::JMPN_M, ref(Target));
  case FNZ:
  case FNC:
  case FNN: {
    // Only relative forms for these: skip over a jump instead
    MCSymbol *Skip = label();
    emit(F == FNZ   ? R88::JMPZ_M
         : F == FNC ? R88::JMPC_M
                    : R88::JMPN_M,
         ref(Skip));
    emit(R88::JMPR_R, ref(Target));
    place(Skip);
    return;
  }
  }
}

// D = the flag, as 0 or 1
void R88AsmPrinter::setFromFlag(Flag F, const MachineOperand &D) {
  if (F == FN || F == FNN) {
    // S is bit 7 of A: into C
    emit(R88::ASL_A);
    F = F == FN ? FC : FNC;
  }
  if (F == FZ || F == FNZ) {
    // A holds what was compared with 0: C = (A != 0)
    emitImm(R88::CPA_I, 1);
  }
  emit(R88::LDAZ); // Keeps C
  if (F == FZ || F == FNC) {
    emit(R88::SBCZ); // 0 - C: 0 or $FF
    emit(R88::INC_A);
  } else {
    emit(R88::ROL_A);
  }
  storeA(byteOf(D, 0));
}

// Shifts: SHL, LSHR, ASHR, by a constant or by a variable amount
void R88AsmPrinter::shift(const MachineInstr &MI, bool Wide, bool Variable) {
  unsigned Opc = MI.getOpcode();
  enum { Left, Logical, Arith } Kind =
      (Opc == R88::SHL8 || Opc == R88::SHL8i || Opc == R88::SHL16 ||
       Opc == R88::SHL16i)
          ? Left
      : (Opc == R88::LSHR8 || Opc == R88::LSHR8i || Opc == R88::LSHR16 ||
         Opc == R88::LSHR16i)
          ? Logical
          : Arith;
  const MachineOperand &D = MI.getOperand(0), &S = MI.getOperand(1),
                       &NO = MI.getOperand(2);

  if (Wide && !Variable) {
    // By a constant: the operands are pseudo-registers
    int64_t N = std::min<int64_t>(NO.getImm() & 0xff, 15);
    Byte DL = byteOf(D, 0), DH = byteOf(D, 1), SL = byteOf(S, 0),
         SH = byteOf(S, 1);
    if (N >= 8) {
      // One byte moves over, and shifts on A
      Scratch Sc(*this, true, false);
      loadA(Kind == Left ? SL : SH);
      for (int64_t I = 8; I != N; ++I) {
        if (Kind == Left) {
          emit(R88::ASL_A);
        } else if (Kind == Logical) {
          emit(R88::LSR_A);
        } else {
          emitImm(R88::CPA_I, 0x80); // C = the sign
          emit(R88::ROR_A);
        }
      }
      if (Kind == Left) {
        storeA(DH);
        emit(R88::LDAZ);
        storeA(DL);
      } else {
        storeA(DL);
        if (Kind == Arith) {
          emitImm(R88::CPA_I, 0x80);
          emit(R88::LDAZ);
          emit(R88::SBCZ); // 0 or $FF
        } else {
          emit(R88::LDAZ);
        }
        storeA(DH);
      }
      return;
    }
    if (N == 0) {
      moveByte(DL, SL);
      moveByte(DH, SH);
      return;
    }
    // Bit by bit, in memory or on B and C, whichever is shorter
    bool InPlace = same(DL, SL) && same(DH, SH);
    bool SaveBC = isLive(R88::BC);
    unsigned CostMem = (InPlace ? 0 : 12) + (Kind == Arith ? 11 : 6) * N;
    unsigned CostBC = (SaveBC ? 4 : 0) + 12 + (Kind == Arith ? 4 : 2) * N;
    if (CostBC < CostMem) {
      Scratch Sc(*this, false, true);
      emit(R88::LDB_M, SH.E);
      emit(R88::LDC_M, SL.E);
      for (int64_t I = 0; I != N; ++I) {
        if (Kind == Left) {
          emit(R88::ASL_C);
          emit(R88::ROL_B);
        } else {
          if (Kind == Logical) {
            emit(R88::LSR_B);
          } else {
            emitImm(R88::CPB_I, 0x80); // C = the sign
            emit(R88::ROR_B);
          }
          emit(R88::ROR_C);
        }
      }
      emit(R88::STB_M, DH.E);
      emit(R88::STC_M, DL.E);
      return;
    }
  }

  Scratch Sc(*this, true, Variable);

  // One step: on A for bytes, in memory for 16 bits
  auto Step = [&]() {
    if (!Wide) {
      if (Kind == Left)
        emit(R88::ASL_A);
      else if (Kind == Logical)
        emit(R88::LSR_A);
      else {
        emitImm(R88::CPA_I, 0x80); // C = the sign
        emit(R88::ROR_A);
      }
      return;
    }
    const MCExpr *Lo = byteOf(D, 0).E, *Hi = byteOf(D, 1).E;
    if (Kind == Left) {
      emit(R88::ASL_M, Lo);
      emit(R88::ROL_M, Hi);
    } else {
      if (Kind == Logical) {
        emit(R88::LSR_M, Hi);
      } else {
        emit(R88::LDA_M, Hi);
        emitImm(R88::CPA_I, 0x80);
        emit(R88::ROR_M, Hi);
      }
      emit(R88::ROR_M, Lo);
    }
  };

  if (Variable)
    emit(R88::LDB_M, byteOf(NO, 0).E); // Before D, which may share its place
  if (!Wide) {
    loadA(byteOf(S, 0));
  } else {
    for (unsigned I = 0; I != 2; ++I)
      moveByte(byteOf(D, I), byteOf(S, I));
  }

  if (!Variable) {
    int64_t N = NO.getImm() & 0xff;
    if (Wide && N >= 8) {
      // A whole byte at once
      const MCExpr *Lo = byteOf(D, 0).E, *Hi = byteOf(D, 1).E;
      if (Kind == Left) {
        emit(R88::LDA_M, Lo);
        emit(R88::STA_M, Hi);
        emit(R88::LDAZ);
        emit(R88::STA_M, Lo);
      } else {
        emit(R88::LDA_M, Hi);
        emit(R88::STA_M, Lo);
        if (Kind == Logical) {
          emit(R88::LDAZ);
        } else {
          emitImm(R88::CPA_I, 0x80);
          emit(R88::LDAZ);
          emit(R88::SBCZ); // 0 or $FF
        }
        emit(R88::STA_M, Hi);
      }
      N -= 8;
    }
    N = std::min<int64_t>(N, Wide ? 15 : 8);
    for (int64_t I = 0; I != N; ++I)
      Step();
  } else {
    // Loop B times
    MCSymbol *Loop = label(), *End = label();
    emit(R88::CPBZ);
    emit(R88::JPNZ_R, ref(Loop));
    emit(R88::JMPR_R, ref(End));
    place(Loop);
    Step();
    emit(R88::DEC_B);
    emit(R88::JPNZ_R, ref(Loop));
    place(End);
  }
  if (!Wide)
    storeA(byteOf(D, 0));
}

// How many bytes addToBC(Off) takes
static unsigned addToBCSize(int64_t Off) {
  Off &= 0xffff;
  if (Off <= 6)
    return Off;
  if (Off >= 0xfffa)
    return 0x10000 - Off;
  return Off >> 8 ? 8 : 7;
}

static cl::opt<bool>
    InlineFrameAccess("r88-inline-frame-access", cl::Hidden,
                      cl::desc("Reach stack slots inline, never through "
                               "__r88_ldf and the like"));

// LD8F, LD16F, ST8F, ST16F: inline, or through runtime/frame.s's
// __r88_ldf and the like when a call is shorter. They take the slot's
// offset plus what they push, at most 255.
void R88AsmPrinter::frameAccess(const MachineInstr &MI) {
  // DD and EE (spilled at -O0 from an asm's "x" operand), which have no
  // byte access: exchanged into BC around the access
  const MachineOperand &V = MI.getOperand(0);
  if (V.getReg() == R88::DD || V.getReg() == R88::EE) {
    unsigned X = V.getReg() == R88::DD ? R88::EXD : R88::EXE;
    MachineOperand BC = MachineOperand::CreateReg(R88::BC, V.isDef());
    emit(X);
    frameAccess(MI, BC);
    emit(X);
    return;
  }
  frameAccess(MI, V);
}

// A dynamic frame access whose value is in BC, B or C, which the access
// points at the slot: the value (and A) wait on the stack meanwhile
void R88AsmPrinter::frameAccessBC(const MachineInstr &MI, MCRegister V,
                                  bool Load, bool Wide) {
  bool FromFP = MI.getOperand(1).isReg();
  int64_t Slot = MI.getOperand(2).getImm();
  if (!FromFP)
    Slot += MI.getOperand(1).getImm();
  auto Point = [&] {
    if (FromFP)
      pointBCAtFP(Slot);
    else
      pointBCAtStack(Slot);
  };
  auto Push = [&](unsigned Opc) {
    emit(Opc);
    ++Pushed;
  };
  auto Pull = [&](unsigned Opc) {
    emit(Opc);
    --Pushed;
  };
  Push(R88::PHA);
  if (!Load) {
    // The value to store, and BC to restore
    Push(R88::PHB);
    Push(R88::PHC);
    if (Wide) {
      Push(R88::PHB);
      Push(R88::PHC);
    } else {
      emit(V == R88::B ? R88::LDA_B : R88::LDA_C);
      Push(R88::PHA);
    }
    Point();
    Pull(R88::PLA);
    emit(R88::STA_IBC);
    if (Wide) {
      emit(R88::INC_BC);
      Pull(R88::PLA);
      emit(R88::STA_IBC);
    }
    Pull(R88::PLC);
    Pull(R88::PLB);
  } else if (Wide) {
    Point();
    emit(R88::LDA_IBC);
    Push(R88::PHA);
    emit(R88::INC_BC);
    emit(R88::LDA_IBC);
    emit(R88::LDB_A);
    Pull(R88::PLA);
    emit(R88::LDC_A);
  } else {
    // The other byte of BC is kept
    Push(R88::PHB);
    Push(R88::PHC);
    Point();
    emit(R88::LDA_IBC);
    Pull(R88::PLC);
    Pull(R88::PLB);
    emit(V == R88::B ? R88::LDB_A : R88::LDC_A);
  }
  Pull(R88::PLA);
}

void R88AsmPrinter::frameAccess(const MachineInstr &MI,
                                const MachineOperand &V) {
  unsigned Opc = MI.getOpcode();
  bool Static = Opc == R88::LD8FS || Opc == R88::LD16FS ||
                Opc == R88::ST8FS || Opc == R88::ST16FS;
  bool Load = Opc == R88::LD8F || Opc == R88::LD16F || Opc == R88::LD8FS ||
              Opc == R88::LD16FS;
  bool Wide = Opc == R88::LD16F || Opc == R88::ST16F ||
              Opc == R88::LD16FS || Opc == R88::ST16FS;
  // The value, then the slot and the offset in it
  int64_t Slot = MI.getOperand(2).getImm();
  if (Static) {
    Scratch Sc(*this, true, false);
    const MCExpr *Addr = plus(symbolOf(MI.getOperand(1)), Slot);
    for (unsigned I = 0, N = Wide ? 2 : 1; I != N; ++I) {
      if (Load) {
        emit(R88::LDA_M, plus(Addr, I));
        storeA(byteOf(V, I));
      } else {
        loadA(byteOf(V, I));
        emit(R88::STA_M, plus(Addr, I));
      }
    }
    return;
  }
  if (V.getReg() == R88::BC || V.getReg() == R88::B || V.getReg() == R88::C)
    return frameAccessBC(MI, V.getReg(), Load, Wide);
  Scratch Sc(*this, true, true);
  bool FromFP = MI.getOperand(1).isReg();
  if (!FromFP)
    Slot += MI.getOperand(1).getImm();
  int64_t Off = Slot + Pushed;
  // Inline: LBCS, the add, and per byte the access and a load or store
  // (3 bytes), with an INC BC between
  unsigned Inline = 1 + addToBCSize(Off) + (Wide ? 9 : 4);
  // A call: the offset (2), JSR (3), and the value moved (3 a byte)
  unsigned Call = 5 + (Wide ? 6 : 3);
  int64_t Extra = Load ? 2 : Wide ? 4 : 3;
  if (!FromFP && !InlineFrameAccess && Call < Inline && Off >= 0 &&
      Off + Extra <= 255) {
    const char *Name = Load ? (Wide ? "__r88_ldf" : "__r88_ldf8")
                            : (Wide ? "__r88_stf" : "__r88_stf8");
    const MCExpr *Fn = ref(OutContext.getOrCreateSymbol(Name));
    if (Load) {
      emitImm(R88::LDA_I, Off + Extra);
      emit(R88::JSR_M, Fn);
      if (Wide) {
        emit(R88::STC_M, byteOf(V, 0).E);
        emit(R88::STB_M, byteOf(V, 1).E);
      } else {
        storeA(byteOf(V, 0));
      }
    } else if (Wide) {
      emit(R88::LDC_M, byteOf(V, 0).E);
      emit(R88::LDB_M, byteOf(V, 1).E);
      emitImm(R88::LDA_I, Off + Extra);
      emit(R88::JSR_M, Fn);
    } else {
      loadA(byteOf(V, 0));
      emitImm(R88::LDC_I, Off + Extra);
      emit(R88::JSR_M, Fn);
    }
    return;
  }
  if (FromFP)
    pointBCAtFP(Slot);
  else
    pointBCAtStack(Slot);
  for (unsigned I = 0, N = Wide ? 2 : 1; I != N; ++I) {
    if (I)
      emit(R88::INC_BC);
    if (Load) {
      emit(R88::LDA_IBC);
      storeA(byteOf(V, I));
    } else {
      loadA(byteOf(V, I));
      emit(R88::STA_IBC);
    }
  }
}

void R88AsmPrinter::emitEndOfAsmFile(Module &M) {
  AsmPrinter::emitEndOfAsmFile(M);
  if (FrameRecords.empty())
    return;

  for (const FrameRecord &Record : FrameRecords) {
    if (!Record.Size)
      continue;
    MCSection *Section = OutContext.getELFSection(
        getR88FrameSectionName(*Record.Fn), ELF::SHT_NOBITS,
        ELF::SHF_ALLOC | ELF::SHF_WRITE);
    OutStreamer->switchSection(Section);
    OutStreamer->emitLabel(Record.Base);
    OutStreamer->emitZeros(Record.Size);
  }

  MCSection *CallGraph = OutContext.getELFSection(
      ".r88.callgraph", ELF::SHT_PROGBITS, 0);
  OutStreamer->switchSection(CallGraph);
  for (const FrameRecord &Record : FrameRecords) {
    OutStreamer->emitValue(
        MCSymbolRefExpr::create(getSymbol(Record.Fn), OutContext), 4);
    if (Record.Size)
      OutStreamer->emitValue(ref(Record.Base), 4);
    else
      OutStreamer->emitIntValue(0, 4);
    OutStreamer->emitIntValue(Record.Size, 4);
    OutStreamer->emitIntValue(Record.Flags, 4);
  }
}

// SP += N, keeping A and BC: in the prologue they may hold arguments, and
// in the epilogue results. Free bytes of __r0-__r7 hold them meanwhile.
void R88AsmPrinter::adjustSP(int64_t N) {
  if (N < 0 && N >= -8) {
    // PHP moves SP down without touching a register
    for (int64_t I = 0; I != -N; ++I)
      emit(R88::PHP);
    return;
  }
  bool SaveA = isLive(R88::A), SaveBC = isLive(R88::BC);
  SmallVector<Byte, 3> Temps;
  unsigned Need = SaveA + 2 * SaveBC;
  for (unsigned R = 0; R != 8 && Temps.size() < Need; ++R)
    for (unsigned Sub : {R88::sub_lo, R88::sub_hi})
      if (Temps.size() < Need) {
        MCRegister Bt = TRI->getSubReg(R88::R0 + R, Sub);
        if (!isLive(Bt))
          Temps.push_back(regByte(Bt, 0));
      }
  if (Temps.size() < Need) {
    if (N > 0)
      report_fatal_error("R88: no free pseudo-register byte for the epilogue");
    for (int64_t I = 0; I != -N; ++I)
      emit(R88::PHP);
    return;
  }
  unsigned T = 0;
  const Byte *TA = SaveA ? &Temps[T++] : nullptr;
  const Byte *TB = SaveBC ? &Temps[T++] : nullptr;
  const Byte *TC = SaveBC ? &Temps[T++] : nullptr;
  if (TA)
    emit(R88::STA_M, TA->E);
  if (TB) {
    emit(R88::STB_M, TB->E);
    emit(R88::STC_M, TC->E);
  }
  emit(R88::LBCS);
  addToBC(N);
  emit(R88::LDS_BC);
  adjustCFA(-N);
  if (TB) {
    emit(R88::LDB_M, TB->E);
    emit(R88::LDC_M, TC->E);
  }
  if (TA)
    emit(R88::LDA_M, TA->E);
}

// Run Body, which moves SP, keeping A and BC, if they are live, in free bytes
// of __r0-__r7 meanwhile: pushing them would move SP too. Used are the
// operands that Body reads, which mustn't be used for that.
void R88AsmPrinter::keepAroundSP(ArrayRef<const MachineOperand *> Used,
                                 function_ref<void()> Body) {
  bool SaveA = isLive(R88::A), SaveBC = isLive(R88::BC);
  unsigned Need = SaveA + 2 * SaveBC;
  SmallVector<Byte, 3> Temps;
  for (unsigned R = 0; R != 8 && Temps.size() < Need; ++R)
    for (unsigned Sub : {R88::sub_lo, R88::sub_hi}) {
      MCRegister Bt = TRI->getSubReg(R88::R0 + R, Sub);
      bool Taken = isLive(Bt);
      for (const MachineOperand *MO : Used)
        Taken |= MO->isReg() && TRI->regsOverlap(MO->getReg(), Bt);
      if (!Taken && Temps.size() < Need)
        Temps.push_back(regByte(Bt, 0));
    }
  if (Temps.size() < Need)
    report_fatal_error("R88: no free pseudo-register byte to keep A and BC "
                       "in while SP moves");
  unsigned T = 0;
  const Byte *TA = SaveA ? &Temps[T++] : nullptr;
  const Byte *TB = SaveBC ? &Temps[T++] : nullptr;
  const Byte *TC = SaveBC ? &Temps[T++] : nullptr;
  if (TA)
    emit(R88::STA_M, TA->E);
  if (TB) {
    emit(R88::STB_M, TB->E);
    emit(R88::STC_M, TC->E);
  }
  Body();
  if (TB) {
    emit(R88::LDB_M, TB->E);
    emit(R88::LDC_M, TC->E);
  }
  if (TA)
    emit(R88::LDA_M, TA->E);
}

// Dynamic stack allocation, and the frame pointer that functions with it
// keep in __r15 (R88Pseudos.td)
void R88AsmPrinter::emitDynamic(const MachineInstr &MI) {
  bool CFI = getFunctionCFISectionType(*MF) != CFISection::None;
  switch (MI.getOpcode()) {
  case R88::DYNALLOC: {
    // SP -= size. The space is above the outgoing arguments' area.
    const MachineOperand &D = MI.getOperand(0), &Size = MI.getOperand(1);
    keepAroundSP({&Size}, [&] {
      emit(R88::LBCS);
      emit(R88::LDA_C);
      opA(R88::SUB_I, byteOf(Size, 0));
      emit(R88::LDC_A);
      emit(R88::LDA_B);
      opA(R88::SBC_I, byteOf(Size, 1));
      emit(R88::LDB_A);
      emit(R88::LDS_BC);
      addToBC(MF->getFrameInfo().getMaxCallFrameSize());
      emit(R88::STC_M, byteOf(D, 0).E);
      emit(R88::STB_M, byteOf(D, 1).E);
    });
    return;
  }
  case R88::STACKSAVE: {
    Scratch Sc(*this, false, true);
    pointBCAtStack(0);
    emit(R88::STC_M, byteOf(MI.getOperand(0), 0).E);
    emit(R88::STB_M, byteOf(MI.getOperand(0), 1).E);
    return;
  }
  case R88::STACKRESTORE: {
    const MachineOperand &S = MI.getOperand(0);
    keepAroundSP({&S}, [&] {
      emit(R88::LDB_M, byteOf(S, 1).E);
      emit(R88::LDC_M, byteOf(S, 0).E);
      emit(R88::LDS_BC);
    });
    return;
  }
  case R88::SETFP: {
    {
      Scratch Sc(*this, false, true);
      pointBCAtStack(0);
      emit(R88::STC_M, regByte(R88::R15, 0).E);
      emit(R88::STB_M, regByte(R88::R15, 1).E);
    }
    if (CFI)
      OutStreamer->emitCFIDefCfaRegister(TRI->getDwarfRegNum(R88::R15, true));
    CfaOnFP = true;
    return;
  }
  case R88::RESTORESP:
    keepAroundSP({}, [&] {
      emit(R88::LDB_M, regByte(R88::R15, 1).E);
      emit(R88::LDC_M, regByte(R88::R15, 0).E);
      emit(R88::LDS_BC);
    });
    if (CFI)
      OutStreamer->emitCFIDefCfaRegister(TRI->getDwarfRegNum(R88::SP, true));
    CfaOnFP = false;
    return;
  }
}

// For measuring code size by pseudo-instruction: llc
// -r88-annotate-pseudos -show-mc-encoding
static cl::opt<bool>
    AnnotatePseudos("r88-annotate-pseudos", cl::Hidden,
                    cl::desc("Start each pseudo-instruction's expansion "
                             "with a comment naming it"));

void R88AsmPrinter::emitInstruction(const MachineInstr *MI) {
  Cur = MI;
  Pushed = 0;
  unsigned Opc = MI->getOpcode();
  if (AnnotatePseudos)
    OutStreamer->emitRawComment(
        " @" + MF->getSubtarget().getInstrInfo()->getName(Opc));
  auto Op = [&](unsigned I) -> const MachineOperand & {
    return MI->getOperand(I);
  };

  switch (Opc) {
  case R88::LDI8:
  case R88::LDI16: {
    Scratch Sc(*this, true, false);
    for (unsigned I = 0, N = Opc == R88::LDI16 ? 2 : 1; I != N; ++I)
      moveByte(byteOf(Op(0), I), byteOf(Op(1), I));
    return;
  }
  case R88::MOV8:
  case R88::MOV16:
    return copy(Op(0), Op(1));

  case R88::ADD8:
  case R88::ADD8i:
  case R88::ADD16:
  case R88::ADD16i:
  case R88::SUB8:
  case R88::SUB8i:
  case R88::SUB16:
  case R88::SUB16i:
  case R88::AND8:
  case R88::AND8i:
  case R88::AND16:
  case R88::AND16i:
  case R88::OR8:
  case R88::OR8i:
  case R88::OR16:
  case R88::OR16i:
  case R88::XOR8:
  case R88::XOR8i:
  case R88::XOR16:
  case R88::XOR16i: {
    unsigned First, Next;
    switch (Opc) {
    case R88::ADD8: case R88::ADD8i: case R88::ADD16: case R88::ADD16i:
      First = R88::ADD_I, Next = R88::ADC_I;
      break;
    case R88::SUB8: case R88::SUB8i: case R88::SUB16: case R88::SUB16i:
      First = R88::SUB_I, Next = R88::SBC_I;
      break;
    case R88::AND8: case R88::AND8i: case R88::AND16: case R88::AND16i:
      First = Next = R88::AND_I;
      break;
    case R88::OR8: case R88::OR8i: case R88::OR16: case R88::OR16i:
      First = Next = R88::ORA_I;
      break;
    default:
      First = Next = R88::XOR_I;
      break;
    }
    Scratch Sc(*this, true, false);
    bool Logic = First == Next;
    bool Started = false; // Whether a carry is passed on
    for (unsigned I = 0, N = width(Op(0)); I != N; ++I) {
      Byte D = byteOf(Op(0), I), L = byteOf(Op(1), I), R = byteOf(Op(2), I);
      bool Num = R.K == Byte::Imm && !R.E;
      int64_t V = R.V & 0xff;
      // Bytes the operand leaves alone, or sets whatever they hold: x+0
      // (with no carry in), x|0, x^0, x&$FF; x&0, x|$FF
      if (Num && (Logic || !Started) &&
          (V == 0 ? First != R88::AND_I : V == 0xff && First == R88::AND_I)) {
        moveByte(D, L);
        continue;
      }
      if (Num && Logic && (V == 0 ? First == R88::AND_I
                                  : V == 0xff && First == R88::ORA_I)) {
        emitImm(R88::LDA_I, V);
        storeA(D);
        continue;
      }
      loadA(L);
      opA(Started ? Next : First, R);
      storeA(D);
      Started = !Logic;
    }
    return;
  }

  case R88::UADDO16:
  case R88::UADDE16:
  case R88::USUBO16:
  case R88::USUBE16: {
    bool Add = Opc == R88::UADDO16 || Opc == R88::UADDE16;
    bool CarryIn = Opc == R88::UADDE16 || Opc == R88::USUBE16;
    Scratch Sc(*this, true, false);
    if (CarryIn) {
      loadA(byteOf(Op(4), 0));
      emit(R88::LSR_A); // C = the carry in
    }
    for (unsigned I = 0; I != 2; ++I) {
      loadA(byteOf(Op(2), I));
      unsigned O = Add ? (I || CarryIn ? R88::ADC_I : R88::ADD_I)
                       : (I || CarryIn ? R88::SBC_I : R88::SUB_I);
      opA(O, byteOf(Op(3), I));
      storeA(byteOf(Op(0), I));
    }
    emit(R88::LDAZ); // Keeps C
    emit(R88::ROL_A);
    storeA(byteOf(Op(1), 0));
    return;
  }

  case R88::SHL8i:
  case R88::LSHR8i:
  case R88::ASHR8i:
    return shift(*MI, false, false);
  case R88::SHL8:
  case R88::LSHR8:
  case R88::ASHR8:
    return shift(*MI, false, true);
  case R88::SHL16i:
  case R88::LSHR16i:
  case R88::ASHR16i:
    return shift(*MI, true, false);
  case R88::SHL16:
  case R88::LSHR16:
  case R88::ASHR16:
    return shift(*MI, true, true);

  case R88::ZEXT16:
  case R88::SEXT16: {
    Scratch Sc(*this, true, false);
    loadA(byteOf(Op(1), 0));
    storeA(byteOf(Op(0), 0));
    if (Opc == R88::SEXT16) {
      emitImm(R88::CPA_I, 0x80); // C = the sign
      emit(R88::LDAZ);
      emit(R88::SBCZ); // 0 or $FF
    } else {
      emit(R88::LDAZ);
    }
    storeA(byteOf(Op(0), 1));
    return;
  }

  case R88::SETCC8:
  case R88::SETCC16: {
    Scratch Sc(*this, true, false);
    Flag F = compare(Op(1), Op(2), CmpInst::Predicate(Op(3).getImm()),
                     Opc == R88::SETCC16);
    setFromFlag(F, Op(0));
    return;
  }

  case R88::SELECT8:
  case R88::SELECT16: {
    Scratch Sc(*this, true, false);
    MCSymbol *True = label(), *End = label();
    unsigned N = width(Op(0));
    auto Same = [&](const MachineOperand &S) {
      for (unsigned I = 0; I != N; ++I)
        if (!same(byteOf(Op(0), I), byteOf(S, I)))
          return false;
      return true;
    };
    auto Move = [&](const MachineOperand &S) {
      for (unsigned I = 0; I != N; ++I)
        moveByte(byteOf(Op(0), I), byteOf(S, I));
    };
    Byte Cond = byteOf(Op(1), 0);
    if (Cond.K == Byte::RegA)
      emit(R88::CPAZ); // Z from A
    else
      loadA(Cond);
    if (Same(Op(2))) {
      // Already the true value: change it only if false
      emit(R88::JPNZ_R, ref(End));
      Move(Op(3));
    } else if (Same(Op(3))) {
      emit(R88::JMPZ_M, ref(End));
      Move(Op(2));
    } else {
      emit(R88::JPNZ_R, ref(True));
      Move(Op(3));
      emit(R88::JMPR_R, ref(End));
      place(True);
      Move(Op(2));
    }
    place(End);
    return;
  }

  case R88::LD8:
  case R88::LD16: {
    Scratch Sc(*this, true, true);
    pointBC(Op(1), Op(2).getImm());
    for (unsigned I = 0, N = width(Op(0)); I != N; ++I) {
      if (I)
        emit(R88::INC_BC);
      emit(R88::LDA_IBC);
      storeA(byteOf(Op(0), I));
    }
    return;
  }
  case R88::ST8:
  case R88::ST16: {
    Scratch Sc(*this, true, true);
    pointBC(Op(1), Op(2).getImm());
    for (unsigned I = 0, N = width(Op(0)); I != N; ++I) {
      if (I)
        emit(R88::INC_BC);
      loadA(byteOf(Op(0), I));
      emit(R88::STA_IBC);
    }
    return;
  }
  case R88::LD8A:
  case R88::LD16A: {
    Scratch Sc(*this, true, false);
    const MCExpr *Addr = symbolOf(Op(1));
    for (unsigned I = 0, N = width(Op(0)); I != N; ++I) {
      emit(R88::LDA_M, plus(Addr, I));
      storeA(byteOf(Op(0), I));
    }
    return;
  }
  case R88::ST8A:
  case R88::ST16A: {
    Scratch Sc(*this, true, false);
    const MCExpr *Addr = symbolOf(Op(1));
    for (unsigned I = 0, N = width(Op(0)); I != N; ++I) {
      loadA(byteOf(Op(0), I));
      emit(R88::STA_M, plus(Addr, I));
    }
    return;
  }
  case R88::LD8F:
  case R88::LD16F:
  case R88::ST8F:
  case R88::ST16F:
  case R88::LD8FS:
  case R88::LD16FS:
  case R88::ST8FS:
  case R88::ST16FS:
    return frameAccess(*MI);
  case R88::FRAMEADDR: {
    Scratch Sc(*this, true, true);
    if (Op(1).isReg())
      pointBCAtFP(Op(2).getImm());
    else
      pointBCAtStack(Op(1).getImm() + Op(2).getImm());
    emit(R88::STC_M, byteOf(Op(0), 0).E);
    emit(R88::STB_M, byteOf(Op(0), 1).E);
    return;
  }
  case R88::FRAMEADDRS: {
    Scratch Sc(*this, true, true);
    const MCExpr *Addr = plus(symbolOf(Op(1)), Op(2).getImm());
    emit(R88::LDB_I, MCSpecifierExpr::create(Addr, R88::S_HI, OutContext));
    emit(R88::LDC_I, MCSpecifierExpr::create(Addr, R88::S_LO, OutContext));
    emit(R88::STC_M, byteOf(Op(0), 0).E);
    emit(R88::STB_M, byteOf(Op(0), 1).E);
    return;
  }
  case R88::ADJSP:
    return adjustSP(Op(0).getImm());
  case R88::DYNALLOC:
  case R88::STACKSAVE:
  case R88::STACKRESTORE:
  case R88::SETFP:
  case R88::RESTORESP:
    return emitDynamic(*MI);

  case R88::BR:
    if (!MI->getParent()->isLayoutSuccessor(Op(0).getMBB()))
      emit(R88::JMPR_R, ref(Op(0).getMBB()->getSymbol()));
    return;
  case R88::BRCC8:
  case R88::BRCC16: {
    Flag F;
    {
      Scratch Sc(*this, true, true);
      F = compare(Op(0), Op(1), CmpInst::Predicate(Op(2).getImm()),
                  Opc == R88::BRCC16);
      // Restoring would change the flags: A and BC are never live at a
      // branch (nothing is passed between blocks in them)
      Sc.A = Sc.BC = false;
      assert(!Pushed && "A or BC live at a branch");
    }
    branchIf(F, Op(3).getMBB()->getSymbol());
    return;
  }
  case R88::BRIND: {
    // JMP (BC) jumps to the address stored at BC: point BC at the
    // pseudo-register that holds the target
    const MCExpr *E = byteOf(Op(0), 0).E;
    emit(R88::LDB_I, MCSpecifierExpr::create(E, R88::S_HI, OutContext));
    emit(R88::LDC_I, MCSpecifierExpr::create(E, R88::S_LO, OutContext));
    emit(R88::JMP_IBC);
    return;
  }
  case R88::BRNZ:
  case R88::BRZ:
    loadA(byteOf(Op(0), 0));
    branchIf(Opc == R88::BRNZ ? FNZ : FZ, Op(1).getMBB()->getSymbol());
    return;

  case R88::CALL:
    emit(R88::JSR_M, symbolOf(Op(0)));
    return;
  case R88::ICALL: {
    // Store the callee and the return address at SP, SP + 2, and "return"
    // to the callee, which returns to Ret
    MCSymbol *Ret = label();
    {
      Scratch Sc(*this, true, true);
      pointBCAtStack(0);
      for (unsigned I = 0; I != 2; ++I) {
        loadA(byteOf(Op(0), I));
        emit(R88::STA_IBC);
        emit(R88::INC_BC);
      }
      emit(R88::LDA_I, MCSpecifierExpr::create(ref(Ret), R88::S_LO, OutContext));
      emit(R88::STA_IBC);
      emit(R88::INC_BC);
      emit(R88::LDA_I, MCSpecifierExpr::create(ref(Ret), R88::S_HI, OutContext));
      emit(R88::STA_IBC);
    }
    // The call-frame information at the RTS is also what a debugger looks up
    // for the return address after it, when SP is 4 higher: that matters
    // more than the RTS itself
    adjustCFA(-4);
    emit(R88::RTS);
    place(Ret);
    // The two RTSs took 4 bytes off the stack: put SP back
    for (unsigned I = 0; I != 4; ++I)
      emit(R88::PHP);
    return;
  }
  case R88::RET:
    emit(R88::RTS);
    // Blocks placed after this one have the frame that this one has freed
    if (MI->getParent() != &MF->back() &&
        getFunctionCFISectionType(*MF) != CFISection::None) {
      OutStreamer->emitCFIDefCfaOffset(
          R88FrameLowering::getStackFrameSize(*MF) + 2);
      if (R88FrameLowering::describesSaved(*MF))
        for (const CalleeSavedInfo &CS :
             MF->getFrameInfo().getCalleeSavedInfo())
          OutStreamer->emitCFIOffset(TRI->getDwarfRegNum(CS.getReg(), true),
                                     R88FrameLowering::getSavedOffset(*MF, CS));
      if (MF->getSubtarget().getFrameLowering()->hasFP(*MF)) {
        OutStreamer->emitCFIDefCfaRegister(
            TRI->getDwarfRegNum(R88::R15, true));
        CfaOnFP = true;
      }
    }
    return;

  default:
    report_fatal_error(Twine("R88: no expansion for ") +
                       MF->getSubtarget().getInstrInfo()->getName(Opc));
  }
}

// An inline asm operand: a pseudo-register is its address, __rN (or
// __rN+1 for a high byte), which instructions take as an absolute operand
bool R88AsmPrinter::PrintAsmOperand(const MachineInstr *MI, unsigned OpNo,
                                    const char *ExtraCode, raw_ostream &O) {
  if (ExtraCode && ExtraCode[0])
    return AsmPrinter::PrintAsmOperand(MI, OpNo, ExtraCode, O);
  const MachineOperand &MO = MI->getOperand(OpNo);
  if (MO.isReg()) {
    // DD and EE ("x"), which have no byte access, by name
    if (MO.getReg() == R88::DD || MO.getReg() == R88::EE) {
      O << StringRef(R88InstPrinter::getRegisterName(MO.getReg())).lower();
      return false;
    }
    Byte B = regByte(MO.getReg(), 0);
    if (B.K == Byte::Mem)
      MAI.printExpr(O, *B.E);
    else
      O << StringRef(R88InstPrinter::getRegisterName(MO.getReg())).lower();
    return false;
  }
  if (MO.isImm()) {
    O << MO.getImm();
    return false;
  }
  return AsmPrinter::PrintAsmOperand(MI, OpNo, ExtraCode, O);
}

// An inline asm memory operand (ABI.md 3.5): a fixed address, or (bc)
bool R88AsmPrinter::PrintAsmMemoryOperand(const MachineInstr *MI,
                                          unsigned OpNo,
                                          const char *ExtraCode,
                                          raw_ostream &O) {
  if (ExtraCode && ExtraCode[0])
    return true;
  const MachineOperand &MO = MI->getOperand(OpNo);
  if (MO.isReg() && MO.getReg() == R88::BC) {
    O << "(bc)";
    return false;
  }
  if (MO.isGlobal()) {
    PrintSymbolOperand(MO, O);
    return false;
  }
  if (MO.isImm()) {
    O << MO.getImm();
    return false;
  }
  return true;
}

char R88AsmPrinter::ID = 0;

INITIALIZE_PASS(R88AsmPrinter, "r88-asm-printer", "Rocket88 Assembly Printer",
                false, false)

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeR88AsmPrinter() {
  RegisterAsmPrinter<R88AsmPrinter> X(getTheR88Target());
}
