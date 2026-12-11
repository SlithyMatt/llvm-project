//===-- R88RegisterInfo.cpp - Rocket88 register information ---------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "R88RegisterInfo.h"
#include "R88FrameLowering.h"
#include "R88.h"
#include "R88MachineFunctionInfo.h"
#include "R88StaticFrame.h"
#include "llvm/ADT/BitVector.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"
#include "R88Subtarget.h"

using namespace llvm;

#define GET_REGINFO_TARGET_DESC
#include "R88GenRegisterInfo.inc"

R88RegisterInfo::R88RegisterInfo() : R88GenRegisterInfo(R88::PC) {}

const MCPhysReg *
R88RegisterInfo::getCalleeSavedRegs(const MachineFunction *MF) const {
  if (MF->getFunction().hasFnAttribute("interrupt"))
    return CSR_R88_Interrupt_SaveList;
  return CSR_R88_SaveList;
}

const uint32_t *R88RegisterInfo::getCallPreservedMask(const MachineFunction &MF,
                                                      CallingConv::ID) const {
  return CSR_R88_RegMask;
}

BitVector R88RegisterInfo::getReservedRegs(const MachineFunction &MF) const {
  BitVector Reserved(getNumRegs());
  Reserved.set(R88::SP);
  Reserved.set(R88::P);
  Reserved.set(R88::PC);
  if (getFrameLowering(MF)->hasFP(MF))
    for (MCRegister R : {R88::R15, R88::R15L, R88::R15H})
      Reserved.set(R);
  return Reserved;
}

const TargetRegisterClass *
R88RegisterInfo::getPointerRegClass(unsigned Kind) const {
  return &R88::Imag16RegClass;
}

// A frame index becomes an offset from SP, as it is in the function's body:
// the stack frame is [SP, SP + stack size), and the return address is just
// above it. The pseudo's next operand is the offset within the object.
bool R88RegisterInfo::eliminateFrameIndex(MachineBasicBlock::iterator II,
                                          int SPAdj, unsigned FIOperandNum,
                                          RegScavenger *RS) const {
  MachineInstr &MI = *II;
  const MachineFrameInfo &MFI = MI.getMF()->getFrameInfo();
  int FI = MI.getOperand(FIOperandNum).getIndex();
  bool Static = R88StaticFrames && !MFI.hasVarSizedObjects();
  bool Fixed = MFI.isFixedObjectIndex(FI);
  int64_t Off = MFI.getObjectOffset(FI) +
                (Static && Fixed ? MFI.getMaxCallFrameSize()
                                 : MFI.getStackSize()) +
                SPAdj;
  MachineOperand &Extra = MI.getOperand(FIOperandNum + 1);
  if (Static && !Fixed) {
    unsigned StaticOpcode = 0;
    switch (MI.getOpcode()) {
    case R88::LD8F:
      StaticOpcode = R88::LD8FS;
      break;
    case R88::LD16F:
      StaticOpcode = R88::LD16FS;
      break;
    case R88::ST8F:
      StaticOpcode = R88::ST8FS;
      break;
    case R88::ST16F:
      StaticOpcode = R88::ST16FS;
      break;
    case R88::FRAMEADDR:
      StaticOpcode = R88::FRAMEADDRS;
      break;
    default:
      return false;
    }
    MI.setDesc(MI.getMF()->getSubtarget<R88Subtarget>()
                   .getInstrInfo()
                   ->get(StaticOpcode));
    MI.getOperand(FIOperandNum).ChangeToES(
        MI.getMF()->getInfo<R88MachineFunctionInfo>()
            ->getFrameSymbolName()
            .data());
  } else {
    // With a frame pointer (getFrameRegister), from it, which is SP as it
    // is after the prologue; but the callee-saved registers' slots are used
    // before it is set and after SP is back from it, so from SP
    bool FromFP = getFrameRegister(*MI.getMF()) == R88::R15;
    for (const CalleeSavedInfo &CS : MFI.getCalleeSavedInfo())
      if (CS.getFrameIdx() == FI)
        FromFP = false;
    if (FromFP) {
      MI.getOperand(FIOperandNum).ChangeToRegister(R88::R15, false);
      Extra.setImm(Off + Extra.getImm());
      return false;
    }
    MI.getOperand(FIOperandNum).ChangeToImmediate(Off + Extra.getImm());
    Extra.setImm(0);
    return false;
  }
  Extra.setImm(Off + Extra.getImm());
  return false;
}

Register R88RegisterInfo::getFrameRegister(const MachineFunction &MF) const {
  return getFrameLowering(MF)->hasFP(MF) ? R88::R15 : R88::SP;
}
