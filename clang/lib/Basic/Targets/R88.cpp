//===--- R88.cpp - Implement Rocket88 target feature support --------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "R88.h"
#include "clang/Basic/MacroBuilder.h"

using namespace clang;
using namespace clang::targets;

R88TargetInfo::R88TargetInfo(const llvm::Triple &Triple,
                             const TargetOptions &Opts)
    : TargetInfo(Triple) {
  TLSSupported = false;
  // Every alignment is 1 (ABI.md 1)
  BoolWidth = BoolAlign = 8;
  ShortWidth = 16;
  ShortAlign = 8;
  IntWidth = 16;
  IntAlign = 8;
  LongWidth = 32;
  LongAlign = 8;
  LongLongWidth = 64;
  LongLongAlign = 8;
  PointerWidth = 16;
  PointerAlign = 8;
  HalfWidth = 16;
  HalfAlign = 8;
  FloatWidth = 32;
  FloatAlign = 8;
  DoubleWidth = 64;
  DoubleAlign = 8;
  LongDoubleWidth = 64;
  LongDoubleAlign = 8;
  LongDoubleFormat = &llvm::APFloat::IEEEdouble();
  SuitableAlign = 8;
  DefaultAlignForAttributeAligned = 8;
  MinGlobalAlign = 8;
  NewAlign = 8;
  ShortAccumWidth = 16;
  ShortAccumAlign = 8;
  AccumWidth = AccumAlign = 32;
  AccumAlign = 8;
  LongAccumWidth = 64;
  LongAccumAlign = 8;
  FractWidth = FractAlign = 16;
  FractAlign = 8;
  LongFractWidth = 32;
  LongFractAlign = 8;
  MaxAtomicPromoteWidth = MaxAtomicInlineWidth = 8;
  SizeType = UnsignedInt;
  PtrDiffType = SignedInt;
  IntPtrType = SignedInt;
  IntMaxType = SignedLongLong;
  Char16Type = UnsignedInt;
  Char32Type = UnsignedLong;
  WCharType = SignedInt;
  WIntType = SignedInt;
  SigAtomicType = UnsignedChar;
  resetDataLayout();
}

static const char *const GCCRegNames[] = {
    "a",    "b",    "c",    "bc",    "dd",    "ee",    "sp",    "p",
    "__r0", "__r1", "__r2", "__r3",  "__r4",  "__r5",  "__r6",  "__r7",
    "__r8", "__r9", "__r10", "__r11", "__r12", "__r13", "__r14", "__r15"};

ArrayRef<const char *> R88TargetInfo::getGCCRegNames() const {
  return llvm::ArrayRef(GCCRegNames);
}

void R88TargetInfo::getTargetDefines(const LangOptions &Opts,
                                     MacroBuilder &Builder) const {
  Builder.defineMacro("__R88__");
  Builder.defineMacro("__rocket88__");
  // A far pointer: 32 bits, a linear address (DESIGN.md 7.3)
  Builder.defineMacro("__far", "__attribute__((address_space(1)))");
}
