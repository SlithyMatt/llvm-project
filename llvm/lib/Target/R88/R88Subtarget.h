//===-- R88Subtarget.h - Rocket88 subtarget --------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_R88_R88SUBTARGET_H
#define LLVM_LIB_TARGET_R88_R88SUBTARGET_H

#include "GISel/R88RegisterBankInfo.h"
#include "R88FrameLowering.h"
#include "R88ISelLowering.h"
#include "R88InstrInfo.h"
#include "llvm/CodeGen/GlobalISel/CallLowering.h"
#include "llvm/CodeGen/GlobalISel/InlineAsmLowering.h"
#include "llvm/CodeGen/GlobalISel/InstructionSelector.h"
#include "llvm/CodeGen/GlobalISel/LegalizerInfo.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"

#define GET_SUBTARGETINFO_HEADER
#include "R88GenSubtargetInfo.inc"

namespace llvm {

class R88TargetMachine;

class R88Subtarget : public R88GenSubtargetInfo {
  R88InstrInfo InstrInfo;
  R88FrameLowering FrameLowering;
  R88TargetLowering TLInfo;
  std::unique_ptr<CallLowering> CallLoweringInfo;
  std::unique_ptr<InlineAsmLowering> InlineAsmLoweringInfo;
  std::unique_ptr<LegalizerInfo> Legalizer;
  std::unique_ptr<R88RegisterBankInfo> RegBankInfo;
  std::unique_ptr<InstructionSelector> InstSelector;

public:
  R88Subtarget(const Triple &TT, StringRef CPU, StringRef FS,
               const R88TargetMachine &TM);
  ~R88Subtarget() override;

  void ParseSubtargetFeatures(StringRef CPU, StringRef TuneCPU, StringRef FS);

  const R88InstrInfo *getInstrInfo() const override { return &InstrInfo; }
  const R88RegisterInfo *getRegisterInfo() const override {
    return &InstrInfo.getRegisterInfo();
  }
  const R88FrameLowering *getFrameLowering() const override {
    return &FrameLowering;
  }
  const R88TargetLowering *getTargetLowering() const override {
    return &TLInfo;
  }
  const CallLowering *getCallLowering() const override {
    return CallLoweringInfo.get();
  }
  const InlineAsmLowering *getInlineAsmLowering() const override {
    return InlineAsmLoweringInfo.get();
  }
  const LegalizerInfo *getLegalizerInfo() const override {
    return Legalizer.get();
  }
  const RegisterBankInfo *getRegBankInfo() const override {
    return RegBankInfo.get();
  }
  InstructionSelector *getInstructionSelector() const override {
    return InstSelector.get();
  }
};

} // namespace llvm

#endif
