//===-- R88FrameLowering.h - Rocket88 stack frames -------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_R88_R88FRAMELOWERING_H
#define LLVM_LIB_TARGET_R88_R88FRAMELOWERING_H

#include "llvm/CodeGen/TargetFrameLowering.h"

namespace llvm {

class R88Subtarget;

// Dynamic frames (docs/ABI.md section 3.4): the prologue moves SP down by
// the frame size and the epilogue moves it back. The frame holds the
// locals, the spills, the callee-saved pseudo-registers and, at its bottom,
// the arguments of the calls the function makes, which are stored there
// rather than pushed. There is no frame pointer.
class R88FrameLowering : public TargetFrameLowering {
  const R88Subtarget &STI;

protected:
  bool hasFPImpl(const MachineFunction &MF) const override { return false; }

public:
  explicit R88FrameLowering(const R88Subtarget &STI);

  void emitPrologue(MachineFunction &MF, MachineBasicBlock &MBB) const override;
  void emitEpilogue(MachineFunction &MF, MachineBasicBlock &MBB) const override;
  bool hasReservedCallFrame(const MachineFunction &MF) const override {
    return true;
  }
  MachineBasicBlock::iterator
  eliminateCallFramePseudoInstr(MachineFunction &MF, MachineBasicBlock &MBB,
                                MachineBasicBlock::iterator I) const override;
};

} // namespace llvm

#endif
