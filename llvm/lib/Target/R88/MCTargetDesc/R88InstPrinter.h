//===-- R88InstPrinter.h - Rocket88 instruction printer ---------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_R88_MCTARGETDESC_R88INSTPRINTER_H
#define LLVM_LIB_TARGET_R88_MCTARGETDESC_R88INSTPRINTER_H

#include "llvm/MC/MCInstPrinter.h"

namespace llvm {

/// Prints instructions in the syntax gas and r88asm share: lda #$12,
/// sta $1234, jmpr label, lda (bc).
class R88InstPrinter : public MCInstPrinter {
public:
  R88InstPrinter(const MCAsmInfo &MAI, const MCInstrInfo &MII,
                 const MCRegisterInfo &MRI)
      : MCInstPrinter(MAI, MII, MRI) {}

  void printInst(const MCInst *MI, uint64_t Address, StringRef Annot,
                 const MCSubtargetInfo &STI, raw_ostream &O) override;
  void printRegName(raw_ostream &O, MCRegister Reg) override;

  // TableGen'erated
  std::pair<const char *, uint64_t>
  getMnemonic(const MCInst &MI) const override;
  void printInstruction(const MCInst *MI, uint64_t Address, raw_ostream &O);
  bool printAliasInstr(const MCInst *MI, uint64_t Address, raw_ostream &O);
  static const char *getRegisterName(MCRegister Reg);

  void printOperand(const MCInst *MI, unsigned OpNo, raw_ostream &O);
  void printImm8(const MCInst *MI, unsigned OpNo, raw_ostream &O);
  void printAddr16(const MCInst *MI, unsigned OpNo, raw_ostream &O);
  void printAddr16(const MCInst *MI, uint64_t Address, unsigned OpNo,
                   raw_ostream &O) {
    printAddr16(MI, OpNo, O);
  }
  void printBrTarget8(const MCInst *MI, uint64_t Address, unsigned OpNo,
                      raw_ostream &O);
  void printNopBytes(const MCInst *MI, unsigned OpNo, raw_ostream &O);
};

} // namespace llvm

#endif
