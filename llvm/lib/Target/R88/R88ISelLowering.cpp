//===-- R88ISelLowering.cpp - Rocket88 lowering ---------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "R88ISelLowering.h"
#include "R88.h"
#include "R88Subtarget.h"

using namespace llvm;

R88TargetLowering::R88TargetLowering(const TargetMachine &TM,
                                     const R88Subtarget &STI)
    : TargetLowering(TM, STI) {
  addRegisterClass(MVT::i8, &R88::Imag8RegClass);
  addRegisterClass(MVT::i16, &R88::Imag16RegClass);
  computeRegisterProperties(STI.getRegisterInfo());
  setStackPointerRegisterToSaveRestore(R88::SP);
  setBooleanContents(ZeroOrOneBooleanContent);
  setMinFunctionAlignment(Align(1));
  setPrefFunctionAlignment(Align(1));
}

TargetLowering::ConstraintType
R88TargetLowering::getConstraintType(StringRef Constraint) const {
  if (Constraint == "a")
    return C_Register;
  if (Constraint == "x")
    return C_RegisterClass;
  return TargetLowering::getConstraintType(Constraint);
}

std::pair<unsigned, const TargetRegisterClass *>
R88TargetLowering::getRegForInlineAsmConstraint(const TargetRegisterInfo *TRI,
                                                StringRef Constraint,
                                                MVT VT) const {
  if (Constraint == "r")
    return {0, VT.getSizeInBits() <= 8 ? &R88::Imag8RegClass
                                       : &R88::Imag16RegClass};
  if (Constraint == "a")
    return {R88::A, &R88::GR8RegClass};
  // BC, DD or EE; a byte in C, as GCC has it (DD's and EE's low bytes
  // aren't operands)
  if (Constraint == "x")
    return VT.getSizeInBits() <= 8
               ? std::pair<unsigned, const TargetRegisterClass *>(
                     R88::C, &R88::GR8RegClass)
               : std::pair<unsigned, const TargetRegisterClass *>(
                     0, &R88::GR16RegClass);
  return TargetLowering::getRegForInlineAsmConstraint(TRI, Constraint, VT);
}
