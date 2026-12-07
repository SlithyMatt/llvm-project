//===-- R88TargetInfo.cpp - Rocket88 target information -------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "TargetInfo/R88TargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"

using namespace llvm;

Target &llvm::getTheR88Target() {
  static Target TheR88Target;
  return TheR88Target;
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void LLVMInitializeR88TargetInfo() {
  RegisterTarget<Triple::r88> X(getTheR88Target(), "r88", "Rocket88",
                                "R88");
}
