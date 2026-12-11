//===-- R88CallLowering.cpp - Rocket88 calls and returns ------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The calling convention of r88-backends' docs/ABI.md section 3. The places
// for arguments are A (8-bit arguments only), then BC, DD, EE and __r0-__r7
// (16 bits each). Each argument, from left to right, takes A if it is one
// byte and A is free, else the next 16-bit places it needs. An argument
// that doesn't fit, and every argument after it, goes on the stack, as do
// the variadic arguments. Results are in A (8 bits), BC (16), BC and DD (32)
// or BC, DD, EE and __r0 (64).
//
// Stack arguments are stored at the bottom of the caller's frame (the call
// frame is reserved), where the callee finds them at SP + 2 when it starts.
//
//===----------------------------------------------------------------------===//

#include "R88CallLowering.h"
#include "R88.h"
#include "R88ISelLowering.h"
#include "R88MachineFunctionInfo.h"
#include "R88Subtarget.h"
#include "llvm/CodeGen/GlobalISel/MachineIRBuilder.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/InstrTypes.h"

using namespace llvm;

R88CallLowering::R88CallLowering(const R88TargetLowering &TLI)
    : CallLowering(&TLI) {}

static const MCPhysReg Places16[] = {R88::BC, R88::DD, R88::EE, R88::R0,
                                     R88::R1, R88::R2, R88::R3, R88::R4,
                                     R88::R5, R88::R6, R88::R7};

namespace {
// Where one argument goes: A or 16-bit places, or the stack
struct Assignment {
  SmallVector<MCPhysReg, 4> Regs;
  unsigned StackOff = 0;
  bool onStack() const { return Regs.empty(); }
};

class Assigner {
  bool AFree = true;
  unsigned Next = 0;
  bool Stacked = false;

public:
  unsigned StackSize = 0;

  Assignment assign(unsigned Bytes, bool ToStack) {
    Assignment As;
    if (!ToStack && !Stacked) {
      if (Bytes == 1 && AFree) {
        AFree = false;
        As.Regs.push_back(R88::A);
        return As;
      }
      unsigned Words = Bytes == 1 ? 1 : Bytes / 2;
      if (Next + Words <= std::size(Places16)) {
        for (unsigned I = 0; I != Words; ++I)
          As.Regs.push_back(Places16[Next++]);
        return As;
      }
      Stacked = true;
    }
    As.StackOff = StackSize;
    StackSize += Bytes;
    return As;
  }
};
} // namespace

// The size of a value in bytes (s1 is a byte), if the convention can pass
// it: one byte, or a whole number of 16-bit words, up to MaxBytes (16 for
// an argument, an integer vector of eight places; 8 for a result)
static std::optional<unsigned> valueBytes(ArrayRef<Register> Regs,
                                          const MachineRegisterInfo &MRI,
                                          unsigned MaxBytes = 8) {
  unsigned Bits = 0;
  for (Register R : Regs) {
    unsigned B = MRI.getType(R).getSizeInBits();
    if (B == 1)
      B = 8;
    if (B % 16 && Regs.size() > 1)
      return std::nullopt;
    Bits += B;
  }
  if (Bits == 8 || (Bits && Bits % 16 == 0 && Bits <= MaxBytes * 8))
    return Bits / 8;
  return std::nullopt;
}

static const LLT S8 = LLT::scalar(8);
static const LLT S16 = LLT::scalar(16);

// The value's 16-bit words, low first
static SmallVector<Register, 4> toWords(MachineIRBuilder &B,
                                        ArrayRef<Register> Regs) {
  MachineRegisterInfo &MRI = *B.getMRI();
  SmallVector<Register, 4> Words;
  for (Register R : Regs) {
    LLT Ty = MRI.getType(R);
    if (Ty.getSizeInBits() == 16) {
      Words.push_back(R);
      continue;
    }
    if (Ty.isPointer())
      R = B.buildPtrToInt(LLT::scalar(Ty.getSizeInBits()), R).getReg(0);
    else if (!Ty.isScalar())
      R = B.buildBitcast(LLT::scalar(Ty.getSizeInBits()), R).getReg(0);
    auto Parts = B.buildUnmerge(S16, R);
    for (unsigned I = 0, E = Parts->getNumOperands() - 1; I != E; ++I)
      Words.push_back(Parts.getReg(I));
  }
  return Words;
}

// Build the value from its 16-bit words
static void fromWords(MachineIRBuilder &B, ArrayRef<Register> Regs,
                      ArrayRef<Register> Words) {
  MachineRegisterInfo &MRI = *B.getMRI();
  for (Register R : Regs) {
    LLT Ty = MRI.getType(R);
    unsigned N = Ty.getSizeInBits() / 16;
    if (N == 1 && Ty.isPointer())
      B.buildIntToPtr(R, Words.front());
    else if (N == 1)
      B.buildCopy(R, Words.front());
    else
      B.buildMergeLikeInstr(R, Words.take_front(N));
    Words = Words.drop_front(N);
  }
}

// A byte value (s1 or s8) widened to s8
static Register byteOf(MachineIRBuilder &B, Register R) {
  if (B.getMRI()->getType(R).getSizeInBits() == 1)
    return B.buildZExt(S8, R).getReg(0);
  return R;
}

// Set a byte value from s8
static void setByte(MachineIRBuilder &B, Register R, Register V8) {
  if (B.getMRI()->getType(R).getSizeInBits() == 1)
    B.buildTrunc(R, V8);
  else
    B.buildCopy(R, V8);
}

bool R88CallLowering::lowerReturn(MachineIRBuilder &B, const Value *Val,
                                  ArrayRef<Register> VRegs,
                                  FunctionLoweringInfo &FLI,
                                  Register SwiftErrorVReg) const {
  MachineFunction &MF = B.getMF();
  MachineRegisterInfo &MRI = MF.getRegInfo();
  SmallVector<MCPhysReg, 4> Uses;

  if (!VRegs.empty()) {
    std::optional<unsigned> Bytes = valueBytes(VRegs, MRI);
    if (!Bytes)
      return false;
    if (*Bytes == 1) {
      B.buildCopy(Register(R88::A), byteOf(B, VRegs[0]));
      Uses.push_back(R88::A);
    } else {
      static const MCPhysReg Results[] = {R88::BC, R88::DD, R88::EE, R88::R0};
      SmallVector<Register, 4> Words = toWords(B, VRegs);
      for (unsigned I = 0; I != Words.size(); ++I) {
        B.buildCopy(Register(Results[I]), Words[I]);
        Uses.push_back(Results[I]);
      }
    }
  } else if (Register S = MF.getInfo<R88MachineFunctionInfo>()->getSRetReg()) {
    B.buildCopy(Register(R88::BC), S);
    Uses.push_back(R88::BC);
  }

  auto Ret = B.buildInstr(R88::RET);
  for (MCPhysReg R : Uses)
    Ret.addUse(R, RegState::Implicit);
  return true;
}

// A function with stack arguments stays in the main code bank, as if it were
// __attribute__((fixed)): a bank stub between its caller and it would move
// them (ABI.md 3.1). The front end has named the sections of fixed and
// banked functions; any other gets .text.fixed.<name>.
static void keepInMainBank(const Function &CF) {
  Function &F = const_cast<Function &>(CF);
  if (F.getSection().starts_with(".text.bank")) {
    F.getContext().diagnose(DiagnosticInfoUnsupported(
        F, "a function with arguments on the stack cannot be in a code bank"));
    return;
  }
  if (!F.hasSection())
    F.setSection((".text.fixed." + F.getName()).str());
}

bool R88CallLowering::lowerFormalArguments(MachineIRBuilder &B,
                                           const Function &F,
                                           ArrayRef<ArrayRef<Register>> VRegs,
                                           FunctionLoweringInfo &FLI) const {
  MachineFunction &MF = B.getMF();
  MachineRegisterInfo &MRI = MF.getRegInfo();
  MachineFrameInfo &MFI = MF.getFrameInfo();
  auto *FuncInfo = MF.getInfo<R88MachineFunctionInfo>();
  MachineBasicBlock &MBB = B.getMBB();
  Assigner As;

  unsigned Idx = 0;
  for (const Argument &Arg : F.args()) {
    ArrayRef<Register> Regs = VRegs[Idx++];
    if (Regs.empty())
      continue;
    if (Arg.hasByValAttr() || Arg.hasInAllocaAttr())
      return false;
    std::optional<unsigned> Bytes = valueBytes(Regs, MRI, 16);
    if (!Bytes)
      return false;
    Assignment A = As.assign(*Bytes, false);
    if (Arg.hasStructRetAttr())
      FuncInfo->setSRetReg(Regs[0]);

    if (A.onStack()) {
      // At SP + 2 when the function starts, after the return address
      unsigned Off = 2 + A.StackOff;
      for (Register R : Regs) {
        LLT Ty = MRI.getType(R);
        unsigned Size = std::max<unsigned>(Ty.getSizeInBits() / 8, 1);
        int FI = MFI.CreateFixedObject(Size, Off, /*IsImmutable=*/true);
        auto Addr = B.buildFrameIndex(LLT::pointer(0, 16), FI);
        auto *MMO = MF.getMachineMemOperand(
            MachinePointerInfo::getFixedStack(MF, FI),
            MachineMemOperand::MOLoad, Size == 1 ? S8 : Ty, Align(1));
        if (Ty.getSizeInBits() == 1)
          setByte(B, R, B.buildLoad(S8, Addr, *MMO).getReg(0));
        else
          B.buildLoad(R, Addr, *MMO);
        Off += Size;
      }
      continue;
    }

    for (MCPhysReg P : A.Regs)
      MBB.addLiveIn(P);
    if (*Bytes == 1) {
      Register V8;
      if (A.Regs[0] == R88::A) {
        V8 = B.buildCopy(S8, Register(R88::A)).getReg(0);
      } else {
        auto W = B.buildCopy(S16, Register(A.Regs[0]));
        V8 = B.buildTrunc(S8, W).getReg(0);
      }
      setByte(B, Regs[0], V8);
      continue;
    }
    SmallVector<Register, 4> Words;
    for (MCPhysReg P : A.Regs)
      Words.push_back(B.buildCopy(S16, Register(P)).getReg(0));
    fromWords(B, Regs, Words);
  }

  if (F.isVarArg())
    FuncInfo->setVarArgsFrameIndex(
        MFI.CreateFixedObject(1, 2 + As.StackSize, /*IsImmutable=*/true));
  if (F.isVarArg() || As.StackSize)
    keepInMainBank(F);
  return true;
}

bool R88CallLowering::lowerCall(MachineIRBuilder &B,
                                CallLoweringInfo &Info) const {
  MachineFunction &MF = B.getMF();
  MachineRegisterInfo &MRI = MF.getRegInfo();
  const R88Subtarget &STI = MF.getSubtarget<R88Subtarget>();
  const R88RegisterInfo *TRI = STI.getRegisterInfo();
  bool Indirect = Info.Callee.isReg();

  unsigned NumFixed = Info.OrigArgs.size();
  if (Info.IsVarArg && Info.CB)
    NumFixed = Info.CB->getFunctionType()->getNumParams();

  // Assign every argument first, for the size of the call frame
  Assigner As;
  SmallVector<Assignment, 8> Assigned;
  for (unsigned I = 0; I != Info.OrigArgs.size(); ++I) {
    const ArgInfo &Arg = Info.OrigArgs[I];
    for (const ISD::ArgFlagsTy &Fl : Arg.Flags)
      if (Fl.isByVal() || Fl.isInAlloca())
        return false;
    std::optional<unsigned> Bytes = valueBytes(Arg.Regs, MRI, 16);
    if (!Bytes)
      return false;
    Assigned.push_back(As.assign(*Bytes, I >= NumFixed));
  }
  // An indirect call has the return address and the callee below the
  // stack arguments (R88AsmPrinter, ICALL)
  unsigned Base = Indirect ? 4 : 0;
  unsigned FrameSize = Base + As.StackSize;

  auto CallSeqStart = B.buildInstr(R88::ADJCALLSTACKDOWN);
  SmallVector<MCPhysReg, 12> Uses;
  for (unsigned I = 0; I != Info.OrigArgs.size(); ++I) {
    const ArgInfo &Arg = Info.OrigArgs[I];
    const Assignment &A = Assigned[I];
    if (A.onStack()) {
      unsigned Off = Base + A.StackOff;
      for (Register R : Arg.Regs) {
        unsigned Bits = MRI.getType(R).getSizeInBits();
        if (Bits <= 8) {
          Register V = MRI.createVirtualRegister(&R88::Imag8RegClass);
          B.buildCopy(V, byteOf(B, R));
          B.buildInstr(R88::ST8F).addUse(V).addImm(Off).addImm(0);
          Off += 1;
          continue;
        }
        for (Register W : toWords(B, R)) {
          Register V = MRI.createVirtualRegister(&R88::Imag16RegClass);
          B.buildCopy(V, W);
          B.buildInstr(R88::ST16F).addUse(V).addImm(Off).addImm(0);
          Off += 2;
        }
      }
      continue;
    }
    if (A.Regs[0] == R88::A) {
      B.buildCopy(Register(R88::A), byteOf(B, Arg.Regs[0]));
      Uses.push_back(R88::A);
      continue;
    }
    if (MRI.getType(Arg.Regs[0]).getSizeInBits() <= 8 &&
        Arg.Regs.size() == 1) {
      auto W = B.buildAnyExt(S16, byteOf(B, Arg.Regs[0]));
      B.buildCopy(Register(A.Regs[0]), W);
      Uses.push_back(A.Regs[0]);
      continue;
    }
    SmallVector<Register, 4> Words = toWords(B, Arg.Regs);
    for (unsigned W = 0; W != Words.size(); ++W) {
      B.buildCopy(Register(A.Regs[W]), Words[W]);
      Uses.push_back(A.Regs[W]);
    }
  }

  auto Call = B.buildInstrNoInsert(Indirect ? R88::ICALL : R88::CALL);
  if (Indirect) {
    Register Ptr = MRI.createVirtualRegister(&R88::Imag16RegClass);
    B.buildCopy(Ptr, Info.Callee.getReg());
    Call.addUse(Ptr);
  } else {
    Call.add(Info.Callee);
  }
  for (MCPhysReg R : Uses)
    Call.addUse(R, RegState::Implicit);
  Call.addRegMask(TRI->getCallPreservedMask(MF, Info.CallConv));

  // The results
  SmallVector<MCPhysReg, 4> Defs;
  ArrayRef<Register> RetRegs = Info.OrigRet.Regs;
  std::optional<unsigned> RetBytes;
  if (!Info.OrigRet.Ty->isVoidTy()) {
    RetBytes = valueBytes(RetRegs, MRI);
    if (!RetBytes)
      return false;
    if (*RetBytes == 1) {
      Defs.push_back(R88::A);
    } else {
      static const MCPhysReg Results[] = {R88::BC, R88::DD, R88::EE, R88::R0};
      for (unsigned I = 0; I != *RetBytes / 2; ++I)
        Defs.push_back(Results[I]);
    }
  }
  for (MCPhysReg R : Defs)
    Call.addDef(R, RegState::Implicit);
  B.insertInstr(Call);

  if (RetBytes) {
    if (*RetBytes == 1) {
      setByte(B, RetRegs[0], B.buildCopy(S8, Register(R88::A)).getReg(0));
    } else {
      SmallVector<Register, 4> Words;
      for (MCPhysReg R : Defs)
        Words.push_back(B.buildCopy(S16, Register(R)).getReg(0));
      fromWords(B, RetRegs, Words);
    }
  }

  CallSeqStart.addImm(FrameSize).addImm(0);
  B.buildInstr(R88::ADJCALLSTACKUP).addImm(FrameSize).addImm(0);
  return true;
}
