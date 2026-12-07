//===-- R88MCAsmInfo.h - Rocket88 asm properties ----------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_R88_MCTARGETDESC_R88MCASMINFO_H
#define LLVM_LIB_TARGET_R88_MCTARGETDESC_R88MCASMINFO_H

#include "llvm/MC/MCAsmInfoELF.h"
#include "llvm/MC/MCExpr.h"

namespace llvm {
class Triple;

class R88MCAsmInfo : public MCAsmInfoELF {
public:
  explicit R88MCAsmInfo(const Triple &TT, const MCTargetOptions &Options);

  void printSpecifierExpr(raw_ostream &OS,
                          const MCSpecifierExpr &Expr) const override;
  bool evaluateAsRelocatableImpl(const MCSpecifierExpr &Expr, MCValue &Res,
                                 const MCAssembler *Asm) const override;
  // A symbol spelled like a register or an operator ("b", "lo") is quoted
  bool isValidUnquotedName(StringRef Name) const override;
};

namespace R88 {
// lo(x), hi(x), page(x), lo(page(x)) and hi(page(x)) (docs/ELF.md)
enum Specifier : uint16_t {
  S_None,
  S_LO = MCSymbolRefExpr::FirstTargetSpecifier,
  S_HI,
  S_PAGE,
  S_PAGE_LO,
  S_PAGE_HI,
};

inline bool isPage(uint16_t S) {
  return S == S_PAGE || S == S_PAGE_LO || S == S_PAGE_HI;
}
} // namespace R88
} // namespace llvm

#endif
