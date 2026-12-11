//===-- R88FrameLowering.cpp - Rocket88 stack frames ----------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "R88FrameLowering.h"
#include "R88InstrInfo.h"
#include "R88StaticFrame.h"
#include "R88Subtarget.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/TargetOpcodes.h"
#include "llvm/MC/MCDwarf.h"

using namespace llvm;

R88FrameLowering::R88FrameLowering(const R88Subtarget &STI)
    : TargetFrameLowering(StackGrowsDown, Align(1), 0, Align(1)), STI(STI) {}

static void emitDefCfaOffset(MachineFunction &MF, MachineBasicBlock &MBB,
                             MachineBasicBlock::iterator I,
                             const TargetInstrInfo &TII, int Offset) {
  unsigned CFIIndex =
      MF.addFrameInst(MCCFIInstruction::cfiDefCfaOffset(nullptr, Offset));
  BuildMI(MBB, I, DebugLoc(), TII.get(TargetOpcode::CFI_INSTRUCTION))
      .addCFIIndex(CFIIndex);
}

uint64_t R88FrameLowering::getStackFrameSize(const MachineFunction &MF) {
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  bool Static = R88StaticFrames && !MFI.hasVarSizedObjects();
  return Static ? MFI.getMaxCallFrameSize() : MFI.getStackSize();
}

bool R88FrameLowering::hasFPImpl(const MachineFunction &MF) const {
  return MF.getFrameInfo().hasVarSizedObjects();
}

void R88FrameLowering::determineCalleeSaves(MachineFunction &MF,
                                            BitVector &SavedRegs,
                                            RegScavenger *RS) const {
  TargetFrameLowering::determineCalleeSaves(MF, SavedRegs, RS);
  // SP comes back from the frame pointer (RESTORESP), not a slot
  SavedRegs.reset(R88::SP);
  if (hasFP(MF))
    SavedRegs.set(R88::R15);
}

// Whether MI restores a callee-saved register from its slot
static bool isRestore(const MachineInstr &MI, const MachineFrameInfo &MFI) {
  if (MI.getOpcode() != R88::LD16F && MI.getOpcode() != R88::LD8F)
    return false;
  const MachineOperand &FI = MI.getOperand(1);
  if (!FI.isFI())
    return false;
  for (const CalleeSavedInfo &CS : MFI.getCalleeSavedInfo())
    if (CS.getFrameIdx() == FI.getIndex())
      return true;
  return false;
}

int64_t R88FrameLowering::getSavedOffset(const MachineFunction &MF,
                                         const CalleeSavedInfo &CS) {
  return MF.getFrameInfo().getObjectOffset(CS.getFrameIdx()) - 2;
}

bool R88FrameLowering::describesSaved(const MachineFunction &MF) {
  return MF.needsFrameMoves() &&
         (!R88StaticFrames || MF.getFrameInfo().hasVarSizedObjects());
}

void R88FrameLowering::emitPrologue(MachineFunction &MF,
                                    MachineBasicBlock &MBB) const {
  uint64_t Size = getStackFrameSize(MF);
  const R88InstrInfo &TII = *STI.getInstrInfo();
  MachineBasicBlock::iterator I = MBB.begin();
  if (Size) {
    BuildMI(MBB, I, DebugLoc(), TII.get(R88::ADJSP))
        .addImm(-int64_t(Size))
        .setMIFlag(MachineInstr::FrameSetup);
    emitDefCfaOffset(MF, MBB, I, TII, Size + 2);
  }

  // Where the callee-saved registers are, after the instructions that save
  // them, which come first; then the frame pointer is set
  const R88RegisterInfo &TRI = *STI.getRegisterInfo();
  for (const CalleeSavedInfo &CS : MF.getFrameInfo().getCalleeSavedInfo()) {
    if (I == MBB.end() || I->getOpcode() != R88::ST16F ||
        I->getOperand(0).getReg() != CS.getReg())
      break;
    ++I;
    if (!describesSaved(MF))
      continue;
    unsigned CFIIndex = MF.addFrameInst(MCCFIInstruction::createOffset(
        nullptr, TRI.getDwarfRegNum(CS.getReg(), true),
        getSavedOffset(MF, CS)));
    BuildMI(MBB, I, DebugLoc(), TII.get(TargetOpcode::CFI_INSTRUCTION))
        .addCFIIndex(CFIIndex);
  }
  if (hasFP(MF))
    BuildMI(MBB, I, DebugLoc(), TII.get(R88::SETFP))
        .setMIFlag(MachineInstr::FrameSetup);
}

void R88FrameLowering::emitEpilogue(MachineFunction &MF,
                                    MachineBasicBlock &MBB) const {
  uint64_t Size = getStackFrameSize(MF);
  const R88InstrInfo &TII = *STI.getInstrInfo();
  MachineBasicBlock::iterator I = MBB.getFirstTerminator();
  // SP back from the frame pointer, before the registers are restored
  if (hasFP(MF)) {
    MachineBasicBlock::iterator R = I;
    while (R != MBB.begin() && isRestore(*std::prev(R), MF.getFrameInfo()))
      --R;
    BuildMI(MBB, R, DebugLoc(), TII.get(R88::RESTORESP))
        .setMIFlag(MachineInstr::FrameDestroy);
  }
  if (!Size)
    return;
  // The callee-saved registers are back
  if (describesSaved(MF)) {
    const R88RegisterInfo &TRI = *STI.getRegisterInfo();
    for (const CalleeSavedInfo &CS : MF.getFrameInfo().getCalleeSavedInfo()) {
      unsigned CFIIndex = MF.addFrameInst(MCCFIInstruction::createRestore(
          nullptr, TRI.getDwarfRegNum(CS.getReg(), true)));
      BuildMI(MBB, I, DebugLoc(), TII.get(TargetOpcode::CFI_INSTRUCTION))
          .addCFIIndex(CFIIndex);
    }
  }
  BuildMI(MBB, I, DebugLoc(), TII.get(R88::ADJSP))
      .addImm(Size)
      .setMIFlag(MachineInstr::FrameDestroy);
  emitDefCfaOffset(MF, MBB, I, TII, 2);
}

MachineBasicBlock::iterator R88FrameLowering::eliminateCallFramePseudoInstr(
    MachineFunction &MF, MachineBasicBlock &MBB,
    MachineBasicBlock::iterator I) const {
  return MBB.erase(I);
}
