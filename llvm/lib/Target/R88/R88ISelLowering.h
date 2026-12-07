//===-- R88ISelLowering.h - Rocket88 lowering ------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Instruction selection is GlobalISel's (GISel/). This holds what the rest
// of code generation asks of a TargetLowering.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_R88_R88ISELLOWERING_H
#define LLVM_LIB_TARGET_R88_R88ISELLOWERING_H

#include "llvm/CodeGen/TargetLowering.h"

namespace llvm {

class R88Subtarget;

class R88TargetLowering : public TargetLowering {
public:
  R88TargetLowering(const TargetMachine &TM, const R88Subtarget &STI);

  // No jump tables yet: a switch becomes compares and branches
  bool areJTsAllowed(const Function *Fn) const override { return false; }

  // Soft float's comparisons (__eqsf2, ...) return an int, as libgcc's
  // word-sized CMPtype does
  MVT::SimpleValueType getCmpLibcallReturnType() const override {
    return MVT::i16;
  }

  // Inline asm: "r" is a pseudo-register, printed as its address (__rN),
  // and "a" is A
  ConstraintType getConstraintType(StringRef Constraint) const override;
  std::pair<unsigned, const TargetRegisterClass *>
  getRegForInlineAsmConstraint(const TargetRegisterInfo *TRI,
                               StringRef Constraint, MVT VT) const override;
};

} // namespace llvm

#endif
