//===-- R88.h - Top-level interface for the Rocket88 target ----*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_R88_R88_H
#define LLVM_LIB_TARGET_R88_R88_H

#include "MCTargetDesc/R88MCTargetDesc.h"

namespace llvm {
class FunctionPass;
class InstructionSelector;
class PassRegistry;
class R88RegisterBankInfo;
class R88Subtarget;
class R88TargetMachine;

InstructionSelector *createR88InstructionSelector(const R88TargetMachine &TM,
                                                  const R88Subtarget &STI,
                                                  const R88RegisterBankInfo &RBI);
void initializeR88AsmPrinterPass(PassRegistry &);
FunctionPass *createR88LowerFarPass();

namespace R88II {
// Target flags on a symbol operand: which byte of its address
enum { MO_NO_FLAG = 0, MO_LO = 1, MO_HI = 2 };
} // namespace R88II
} // namespace llvm

#endif
