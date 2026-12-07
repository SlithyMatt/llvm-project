//===-- R88InstPrinter.cpp - Rocket88 instruction printer -----------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "R88InstPrinter.h"
#include "MCTargetDesc/R88MCTargetDesc.h"
#include "llvm/MC/MCAsmInfo.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/Support/Casting.h"
#include "llvm/Support/Format.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;

#define DEBUG_TYPE "asm-printer"

#define PRINT_ALIAS_INSTR
#include "R88GenAsmWriter.inc"

void R88InstPrinter::printInst(const MCInst *MI, uint64_t Address,
                               StringRef Annot, const MCSubtargetInfo &STI,
                               raw_ostream &O) {
  switch (MI->getOpcode()) {
  case R88::NOP_ALT1:
  case R88::NOP_ALT2:
  case R88::NOP_ALT3:
    // An undocumented NOP: its bytes, as objdump shows them, so that it
    // stands out and assembles back to the same bytes
    printNopBytes(MI, 0, O);
    break;
  default:
    // An #imm8 instruction whose operand isn't known yet is shown as the
    // #imm8 form, which it is in the source
    if (const R88::ZeroForm *Z = R88::getZeroForm(MI->getOpcode());
        Z && Z->Relax == MI->getOpcode()) {
      MCInst Imm(*MI);
      Imm.setOpcode(Z->Imm);
      printInstruction(&Imm, Address, O);
      break;
    }
    printInstruction(MI, Address, O);
    break;
  }
  printAnnotation(O, Annot);
}

void R88InstPrinter::printRegName(raw_ostream &O, MCRegister Reg) {
  O << getRegisterName(Reg);
}

void R88InstPrinter::printOperand(const MCInst *MI, unsigned OpNo,
                                  raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  if (Op.isReg())
    printRegName(O, Op.getReg());
  else if (Op.isImm())
    O << Op.getImm();
  else
    MAI.printExpr(O, *Op.getExpr());
}

// An operand's value, if it is a number: decoded, or written as one
static std::optional<int64_t> constant(const MCOperand &Op) {
  if (Op.isImm())
    return Op.getImm();
  if (const auto *CE = dyn_cast<MCConstantExpr>(Op.getExpr()))
    return CE->getValue();
  return std::nullopt;
}

void R88InstPrinter::printImm8(const MCInst *MI, unsigned OpNo,
                               raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  O << '#';
  if (auto V = constant(Op))
    O << format("$%02X", unsigned(*V & 0xff));
  else
    MAI.printExpr(O, *Op.getExpr());
}

void R88InstPrinter::printAddr16(const MCInst *MI, unsigned OpNo,
                                 raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  if (auto V = constant(Op))
    O << format("$%04X", unsigned(*V & 0xffff));
  else
    MAI.printExpr(O, *Op.getExpr());
}

void R88InstPrinter::printBrTarget8(const MCInst *MI, uint64_t Address,
                                    unsigned OpNo, raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  if (!Op.isImm()) {
    MAI.printExpr(O, *Op.getExpr());
    return;
  }
  // The offset is from the next instruction, 2 bytes on
  int64_t Off = Op.getImm() + 2;
  if (PrintBranchImmAsAddress)
    O << format("$%04X", unsigned((Address + Off) & 0xffff));
  else
    O << ". " << (Off < 0 ? "- " : "+ ") << (Off < 0 ? -Off : Off);
}

void R88InstPrinter::printNopBytes(const MCInst *MI, unsigned OpNo,
                                   raw_ostream &O) {
  uint64_t Bytes = MI->getOperand(OpNo).getImm();
  unsigned N = MII.get(MI->getOpcode()).getSize();
  O << "\t.byte\t";
  for (unsigned I = 0; I != N; ++I)
    O << (I ? ", " : "") << format("$%02X", unsigned((Bytes >> (8 * I)) & 0xff));
  O << "\t; nop";
}
