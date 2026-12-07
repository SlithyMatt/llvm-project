//===-- R88FixupKinds.h - Rocket88 fixups -----------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_R88_MCTARGETDESC_R88FIXUPKINDS_H
#define LLVM_LIB_TARGET_R88_MCTARGETDESC_R88FIXUPKINDS_H

#include "llvm/MC/MCFixup.h"

namespace llvm::R88 {
enum Fixups {
  // A #imm8 operand: R_R88_8, or with lo()/hi()/page() the LO8, HI8,
  // PAGE_LO8 or PAGE_HI8 relocation
  fixup_r88_imm8 = FirstTargetFixupKind,
  // An abs16 operand: R_R88_16
  fixup_r88_addr16,
  // The address of a JMP or JSR: R_R88_CALL16, which ld sends through a bank
  // stub when it calls into a code bank
  fixup_r88_call16,
  // A relative branch's offset, from the next instruction: R_R88_PCREL8
  fixup_r88_pcrel8,
  // The operand of a #imm8 instruction emitted in its Zero form, for
  // relaxation to look at. It has no bits and never becomes a relocation.
  fixup_r88_zero,

  LastTargetFixupKind,
  NumTargetFixupKinds = LastTargetFixupKind - FirstTargetFixupKind
};
} // namespace llvm::R88

#endif
