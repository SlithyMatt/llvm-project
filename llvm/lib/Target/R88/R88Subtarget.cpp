//===-- R88Subtarget.cpp - Rocket88 subtarget -----------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "R88Subtarget.h"
#include "GISel/R88CallLowering.h"
#include "GISel/R88LegalizerInfo.h"
#include "R88.h"
#include "R88TargetMachine.h"

using namespace llvm;

#define DEBUG_TYPE "r88-subtarget"

#define GET_SUBTARGETINFO_TARGET_DESC
#define GET_SUBTARGETINFO_CTOR
#include "R88GenSubtargetInfo.inc"

R88Subtarget::R88Subtarget(const Triple &TT, StringRef CPU, StringRef FS,
                           const R88TargetMachine &TM)
    : R88GenSubtargetInfo(TT, CPU, /*TuneCPU=*/CPU, FS), InstrInfo(*this),
      FrameLowering(*this), TLInfo(TM, *this) {
  ParseSubtargetFeatures(CPU.empty() ? "rocket88" : CPU, CPU, FS);
  CallLoweringInfo.reset(new R88CallLowering(TLInfo));
  InlineAsmLoweringInfo.reset(new InlineAsmLowering(&TLInfo));
  Legalizer.reset(new R88LegalizerInfo(*this));
  RegBankInfo.reset(new R88RegisterBankInfo(*getRegisterInfo()));
  InstSelector.reset(createR88InstructionSelector(TM, *this, *RegBankInfo));
}

R88Subtarget::~R88Subtarget() = default;
