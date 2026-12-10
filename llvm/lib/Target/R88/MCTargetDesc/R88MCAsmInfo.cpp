//===-- R88MCAsmInfo.cpp - Rocket88 asm properties ------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "R88MCAsmInfo.h"
#include "llvm/MC/MCAssembler.h"
#include "llvm/MC/MCValue.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;

R88MCAsmInfo::R88MCAsmInfo(const Triple &TT, const MCTargetOptions &Options)
    : MCAsmInfoELF(Options) {
  // DWARF addresses are 32 bits, so that debug information can give banked
  // code's load addresses later (docs/DESIGN.md, M8).
  CodePointerSize = 4;
  CalleeSaveStackSlotSize = 2;

  // The syntax of gas and r88asm: ; comments, $FF and %1010 numbers, and #
  // for immediates.
  CommentString = ";";
  UseMotorolaIntegers = true;

  Data16bitsDirective = "\t.2byte\t";
  Data32bitsDirective = "\t.4byte\t";
  Data64bitsDirective = nullptr;
  ZeroDirective = "\t.zero\t";
  AlignmentIsInBytes = true;
  UsesELFSectionDirectiveForBSS = true;
  SupportsDebugInformation = true;
  ExceptionsType = ExceptionHandling::DwarfCFI;
}

static const char *specifierName(uint16_t S) {
  switch (S) {
  case R88::S_LO:
    return "lo";
  case R88::S_HI:
    return "hi";
  case R88::S_PAGE:
    return "page";
  default:
    return nullptr;
  }
}

void R88MCAsmInfo::printSpecifierExpr(raw_ostream &OS,
                                      const MCSpecifierExpr &Expr) const {
  uint16_t S = Expr.getSpecifier();
  if (S == R88::S_PAGE_LO || S == R88::S_PAGE_HI) {
    OS << (S == R88::S_PAGE_LO ? "lo(page(" : "hi(page(");
    printExpr(OS, *Expr.getSubExpr());
    OS << "))";
    return;
  }
  OS << specifierName(S) << '(';
  printExpr(OS, *Expr.getSubExpr());
  OS << ')';
}

bool R88MCAsmInfo::evaluateAsRelocatableImpl(const MCSpecifierExpr &Expr,
                                             MCValue &Res,
                                             const MCAssembler *Asm) const {
  MCValue V;
  if (!Expr.getSubExpr()->evaluateAsRelocatable(V, Asm) || V.getSpecifier())
    return false;
  uint16_t S = Expr.getSpecifier();
  // An absolute value's lo() and hi() are known now; PAGE() needs the
  // linker, which knows the board's page size, as in gas.
  if (V.isAbsolute() && !R88::isPage(S)) {
    int64_t C = V.getConstant();
    Res = MCValue::get(S == R88::S_LO ? (C & 0xff) : ((C >> 8) & 0xff));
    return true;
  }
  if (V.getSubSym())
    return false;
  Res = MCValue::get(V.getAddSym(), nullptr, V.getConstant(), S);
  return true;
}

bool R88MCAsmInfo::isValidUnquotedName(StringRef Name) const {
  for (const char *Reserved : {"a", "b", "c", "p", "bc", "dd", "ee", "lo", "hi", "page"})
    if (Name.equals_insensitive(Reserved))
      return false;
  return MCAsmInfoELF::isValidUnquotedName(Name);
}
