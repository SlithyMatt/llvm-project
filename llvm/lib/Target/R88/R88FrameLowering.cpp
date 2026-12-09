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

using namespace llvm;

R88FrameLowering::R88FrameLowering(const R88Subtarget &STI)
    : TargetFrameLowering(StackGrowsDown, Align(1), 0, Align(1)), STI(STI) {}

void R88FrameLowering::emitPrologue(MachineFunction &MF,
                                    MachineBasicBlock &MBB) const {
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  bool Static = R88StaticFrames && !MFI.hasVarSizedObjects();
  uint64_t Size = Static ? MFI.getMaxCallFrameSize() : MFI.getStackSize();
  if (!Size)
    return;
  BuildMI(MBB, MBB.begin(), DebugLoc(), STI.getInstrInfo()->get(R88::ADJSP))
      .addImm(-int64_t(Size))
      .setMIFlag(MachineInstr::FrameSetup);
}

void R88FrameLowering::emitEpilogue(MachineFunction &MF,
                                    MachineBasicBlock &MBB) const {
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  bool Static = R88StaticFrames && !MFI.hasVarSizedObjects();
  uint64_t Size = Static ? MFI.getMaxCallFrameSize() : MFI.getStackSize();
  if (!Size)
    return;
  MachineBasicBlock::iterator I = MBB.getFirstTerminator();
  BuildMI(MBB, I, DebugLoc(), STI.getInstrInfo()->get(R88::ADJSP))
      .addImm(Size)
      .setMIFlag(MachineInstr::FrameDestroy);
}

MachineBasicBlock::iterator R88FrameLowering::eliminateCallFramePseudoInstr(
    MachineFunction &MF, MachineBasicBlock &MBB,
    MachineBasicBlock::iterator I) const {
  return MBB.erase(I);
}
