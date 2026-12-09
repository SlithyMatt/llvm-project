//===-- R88AsmBackend.cpp - Rocket88 assembler backend --------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/R88FixupKinds.h"
#include "MCTargetDesc/R88MCAsmInfo.h"
#include "MCTargetDesc/R88MCTargetDesc.h"
#include "llvm/MC/MCAsmBackend.h"
#include "llvm/MC/MCAssembler.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCELFObjectWriter.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCObjectWriter.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/MCSymbolELF.h"
#include "llvm/MC/MCValue.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;

namespace {
class R88AsmBackend : public MCAsmBackend {
public:
  R88AsmBackend() : MCAsmBackend(llvm::endianness::little) {}

  std::unique_ptr<MCObjectTargetWriter>
  createObjectTargetWriter() const override {
    return createR88ELFObjectWriter();
  }

  MCFixupKindInfo getFixupKindInfo(MCFixupKind Kind) const override {
    const static MCFixupKindInfo Infos[R88::NumTargetFixupKinds] = {
        // name               offset bits flags
        {"fixup_r88_imm8", 0, 8, 0},
        {"fixup_r88_addr16", 0, 16, 0},
        {"fixup_r88_call16", 0, 16, 0},
        {"fixup_r88_pcrel8", 0, 8, 0},
        {"fixup_r88_zero", 0, 0, 0},
    };
    if (Kind < FirstTargetFixupKind)
      return MCAsmBackend::getFixupKindInfo(Kind);
    return Infos[Kind - FirstTargetFixupKind];
  }

  // A relative branch to a global symbol in its own section is resolved,
  // as gas does it: nothing on the Rocket88 can preempt a symbol. (LLVM's
  // ELF writer keeps a relocation for it.) Weak symbols keep theirs.
  std::optional<bool> evaluateFixup(const MCFragment &F, MCFixup &Fixup,
                                    MCValue &Target,
                                    uint64_t &Value) override {
    const auto *Add = static_cast<const MCSymbolELF *>(Target.getAddSym());
    if (!Fixup.isPCRel() || !Add || Target.getSubSym() || Target.getSpecifier() ||
        !Add->isDefined() || Add->isAbsolute() || Add->isVariable() ||
        Add->getBinding() != ELF::STB_GLOBAL ||
        &Add->getSection() != F.getParent())
      return {};
    Value = Target.getConstant() + Asm->getSymbolOffset(*Add) -
            (Asm->getFragmentOffset(F) + Fixup.getOffset());
    return true;
  }

  void applyFixup(const MCFragment &F, const MCFixup &Fixup,
                  const MCValue &Target, uint8_t *Data, uint64_t Value,
                  bool IsResolved) override;

  bool mayNeedRelaxation(unsigned Opcode, ArrayRef<MCOperand> Operands,
                         const MCSubtargetInfo &STI) const override {
    if (Opcode == R88::JMPR_R || Opcode == R88::JSRR_R)
      return true;
    const R88::ZeroForm *Z = R88::getZeroForm(Opcode);
    return Z && Z->Relax == Opcode;
  }

  bool fixupNeedsRelaxationAdvanced(const MCFragment &, const MCFixup &Fixup,
                                    const MCValue &Target, uint64_t Value,
                                    bool Resolved) const override {
    if (Fixup.getKind() == R88::fixup_r88_pcrel8)
      return !Resolved || static_cast<int64_t>(Value) < -128 ||
             static_cast<int64_t>(Value) > 127;
    if (Fixup.getKind() == R88::fixup_r88_zero)
      return !Resolved || Value != 0 || R88::isPage(Target.getSpecifier());
    return false;
  }

  void relaxInstruction(MCInst &Inst,
                        const MCSubtargetInfo &STI) const override {
    if (Inst.getOpcode() == R88::JMPR_R)
      Inst.setOpcode(R88::JMP_M);
    else if (Inst.getOpcode() == R88::JSRR_R)
      Inst.setOpcode(R88::JSR_M);
    else
      Inst.setOpcode(R88::getZeroForm(Inst.getOpcode())->Imm);
  }

  bool writeNopData(raw_ostream &OS, uint64_t Count,
                    const MCSubtargetInfo *STI) const override {
    OS.write_zeros(Count); // $00 is NOP, the only one the toolchain makes
    return true;
  }
};
} // namespace

void R88AsmBackend::applyFixup(const MCFragment &F, const MCFixup &Fixup,
                               const MCValue &Target, uint8_t *Data,
                               uint64_t Value, bool IsResolved) {
  unsigned Kind = Fixup.getKind();
  uint16_t Spec = Target.getSpecifier();
  if (Kind == R88::fixup_r88_zero)
    return; // Resolved to 0, or the instruction would have been relaxed
  // PAGE() needs the board's page size, which only the linker knows
  if (R88::isPage(Spec))
    IsResolved = false;
  maybeAddReloc(F, Fixup, Target, Value, IsResolved);
  if (!IsResolved)
    return; // Relocations carry their addends (RELA): leave the field 0

  MCContext &Ctx = getContext();
  int64_t V = Value;
  unsigned Bytes = 0;
  switch (Kind) {
  case R88::fixup_r88_imm8:
  case FK_Data_1:
    if (Spec == R88::S_None && (V < -128 || V > 255))
      Ctx.reportError(Fixup.getLoc(), "value doesn't fit in a byte");
    Bytes = 1;
    break;
  case R88::fixup_r88_addr16:
  case R88::fixup_r88_call16:
  case FK_Data_2:
    if (Spec == R88::S_None && (V < -32768 || V > 65535))
      Ctx.reportError(Fixup.getLoc(), "value doesn't fit in 16 bits");
    Bytes = 2;
    break;
  case R88::fixup_r88_pcrel8:
    if (V < -128 || V > 127)
      Ctx.reportError(Fixup.getLoc(),
                      "branch target out of range (" + Twine(V) +
                          " bytes from the next instruction)");
    Bytes = 1;
    break;
  case FK_Data_4:
    Bytes = 4;
    break;
  default:
    Ctx.reportError(Fixup.getLoc(), "unsupported fixup");
    return;
  }
  for (unsigned I = 0; I != Bytes; ++I)
    Data[I] = uint8_t(Value >> (8 * I));
}

MCAsmBackend *llvm::createR88AsmBackend(const Target &T,
                                        const MCSubtargetInfo &STI,
                                        const MCRegisterInfo &MRI,
                                        const MCTargetOptions &Options) {
  return new R88AsmBackend();
}
