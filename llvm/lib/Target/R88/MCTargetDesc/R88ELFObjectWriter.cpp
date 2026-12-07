//===-- R88ELFObjectWriter.cpp - Rocket88 ELF writer ----------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The relocations of r88-backends' docs/ELF.md (v0).
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/R88FixupKinds.h"
#include "MCTargetDesc/R88MCAsmInfo.h"
#include "MCTargetDesc/R88MCTargetDesc.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCELFObjectWriter.h"
#include "llvm/MC/MCFixup.h"
#include "llvm/MC/MCSymbolELF.h"
#include "llvm/MC/MCValue.h"

using namespace llvm;

namespace {
class R88ELFObjectWriter : public MCELFObjectTargetWriter {
public:
  R88ELFObjectWriter()
      : MCELFObjectTargetWriter(/*Is64Bit=*/false, ELF::ELFOSABI_NONE,
                                ELF::EM_R88, /*HasRelocationAddend=*/true) {}

  unsigned getRelocType(const MCFixup &Fixup, const MCValue &Target,
                        bool IsPCRel) const override;

  // ld sends references to a banked function's address through a bank stub,
  // so it must see that the target is a function: keep relocations against
  // functions on the function's own symbol, as gas does.
  bool needsRelocateWithSymbol(const MCValue &V, unsigned Type) const override {
    const auto *Sym = static_cast<const MCSymbolELF *>(V.getAddSym());
    return Sym && Sym->getType() == ELF::STT_FUNC;
  }
};
} // namespace

unsigned R88ELFObjectWriter::getRelocType(const MCFixup &Fixup,
                                          const MCValue &Target,
                                          bool IsPCRel) const {
  uint16_t Spec = Target.getSpecifier();
  unsigned Kind = Fixup.getKind();
  switch (Spec) {
  case R88::S_LO:
    return ELF::R_R88_LO8;
  case R88::S_HI:
    return ELF::R_R88_HI8;
  case R88::S_PAGE_LO:
    return ELF::R_R88_PAGE_LO8;
  case R88::S_PAGE_HI:
    return ELF::R_R88_PAGE_HI8;
  case R88::S_PAGE:
    if (Kind == FK_Data_2)
      return ELF::R_R88_PAGE16;
    getContext().reportError(Fixup.getLoc(),
                             "page() needs a 16-bit field, or lo() or hi()");
    return ELF::R_R88_NONE;
  default:
    break;
  }
  switch (Kind) {
  case R88::fixup_r88_imm8:
  case FK_Data_1:
    return ELF::R_R88_8;
  case R88::fixup_r88_addr16:
  case FK_Data_2:
    return ELF::R_R88_16;
  case R88::fixup_r88_call16:
    return ELF::R_R88_CALL16;
  case R88::fixup_r88_pcrel8:
    return ELF::R_R88_PCREL8;
  case FK_Data_4:
    return ELF::R_R88_32;
  default:
    getContext().reportError(Fixup.getLoc(), "unsupported relocation");
    return ELF::R_R88_NONE;
  }
}

std::unique_ptr<MCObjectTargetWriter> llvm::createR88ELFObjectWriter() {
  return std::make_unique<R88ELFObjectWriter>();
}
