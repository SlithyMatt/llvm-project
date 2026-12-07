//===-- R88MCCodeEmitter.cpp - Rocket88 instruction encoder ---------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/R88FixupKinds.h"
#include "MCTargetDesc/R88MCTargetDesc.h"
#include "llvm/MC/MCCodeEmitter.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCFixup.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/Support/ErrorHandling.h"

using namespace llvm;

namespace {
class R88MCCodeEmitter : public MCCodeEmitter {
  const MCInstrInfo &MCII;
  MCContext &Ctx;

  // An operand's value, or 0 and a fixup at Offset (the operand follows the
  // opcode byte)
  uint64_t operand(const MCOperand &MO, unsigned Kind, bool PCRel,
                   SmallVectorImpl<MCFixup> &Fixups) const {
    if (MO.isImm())
      return MO.getImm();
    const MCExpr *E = MO.getExpr();
    int64_t V;
    if (!PCRel && E->evaluateAsAbsolute(V))
      return V;
    if (PCRel) // Relative to the next instruction: the addend's -1
      E = MCBinaryExpr::create(MCBinaryExpr::Sub, E,
                               MCConstantExpr::create(1, Ctx), Ctx,
                               E->getLoc());
    Fixups.push_back(MCFixup::create(1, E, Kind, PCRel));
    return 0;
  }

public:
  R88MCCodeEmitter(const MCInstrInfo &MCII, MCContext &Ctx)
      : MCII(MCII), Ctx(Ctx) {}

  uint64_t getBinaryCodeForInstr(const MCInst &MI,
                                 SmallVectorImpl<MCFixup> &Fixups,
                                 const MCSubtargetInfo &STI) const;

  uint64_t getMachineOpValue(const MCInst &MI, const MCOperand &MO,
                             SmallVectorImpl<MCFixup> &Fixups,
                             const MCSubtargetInfo &STI) const {
    llvm_unreachable("every R88 operand has an encoder method");
  }
  uint64_t getImm8OpValue(const MCInst &MI, unsigned Op,
                          SmallVectorImpl<MCFixup> &Fixups,
                          const MCSubtargetInfo &STI) const {
    return operand(MI.getOperand(Op), R88::fixup_r88_imm8, false, Fixups) &
           0xff;
  }
  uint64_t getAddr16OpValue(const MCInst &MI, unsigned Op,
                            SmallVectorImpl<MCFixup> &Fixups,
                            const MCSubtargetInfo &STI) const {
    return operand(MI.getOperand(Op), R88::fixup_r88_addr16, false, Fixups) &
           0xffff;
  }
  uint64_t getCall16OpValue(const MCInst &MI, unsigned Op,
                            SmallVectorImpl<MCFixup> &Fixups,
                            const MCSubtargetInfo &STI) const {
    return operand(MI.getOperand(Op), R88::fixup_r88_call16, false, Fixups) &
           0xffff;
  }
  uint64_t getBrTarget8OpValue(const MCInst &MI, unsigned Op,
                               SmallVectorImpl<MCFixup> &Fixups,
                               const MCSubtargetInfo &STI) const {
    return operand(MI.getOperand(Op), R88::fixup_r88_pcrel8, true, Fixups) &
           0xff;
  }

  void encodeInstruction(const MCInst &MI, SmallVectorImpl<char> &CB,
                         SmallVectorImpl<MCFixup> &Fixups,
                         const MCSubtargetInfo &STI) const override {
    unsigned Opcode = MI.getOpcode();
    const R88::ZeroForm *Z = R88::getZeroForm(Opcode);
    if (Z && Z->Relax == Opcode) {
      // The Zero form's opcode, and the operand for relaxation to look at
      MCInst ZI;
      ZI.setOpcode(Z->Zero);
      uint64_t Bits = getBinaryCodeForInstr(ZI, Fixups, STI);
      CB.push_back(char(Bits));
      Fixups.push_back(MCFixup::create(1, MI.getOperand(0).getExpr(),
                                       R88::fixup_r88_zero));
      return;
    }
    const MCInstrDesc &Desc = MCII.get(Opcode);
    if (Desc.isPseudo())
      report_fatal_error("R88: can't encode " + Twine(MCII.getName(Opcode)));
    uint64_t Bits = getBinaryCodeForInstr(MI, Fixups, STI);
    for (unsigned I = 0, N = Desc.getSize(); I != N; ++I)
      CB.push_back(char(Bits >> (8 * I)));
  }
};
} // namespace

#include "R88GenMCCodeEmitter.inc"

MCCodeEmitter *llvm::createR88MCCodeEmitter(const MCInstrInfo &MCII,
                                            MCContext &Ctx) {
  return new R88MCCodeEmitter(MCII, Ctx);
}
