//===-- R88MCTargetDesc.h - Rocket88 target descriptions --------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_R88_MCTARGETDESC_R88MCTARGETDESC_H
#define LLVM_LIB_TARGET_R88_MCTARGETDESC_R88MCTARGETDESC_H

#include <cstdint>
#include <memory>

namespace llvm {
class MCAsmBackend;
class MCCodeEmitter;
class MCContext;
class MCInstrInfo;
class MCObjectTargetWriter;
class MCRegisterInfo;
class MCSubtargetInfo;
class MCTargetOptions;
class Target;

MCCodeEmitter *createR88MCCodeEmitter(const MCInstrInfo &MCII,
                                      MCContext &Ctx);
MCAsmBackend *createR88AsmBackend(const Target &T, const MCSubtargetInfo &STI,
                                  const MCRegisterInfo &MRI,
                                  const MCTargetOptions &Options);
std::unique_ptr<MCObjectTargetWriter> createR88ELFObjectWriter();

namespace R88 {
/// The #imm8 form, the Zero form and the relaxable pseudo of an opcode, if it
/// is one of the three (R88ZeroForms.inc).
struct ZeroForm {
  unsigned Imm, Zero, Relax;
};
const ZeroForm *getZeroForm(unsigned Opcode);
} // namespace R88
} // namespace llvm

// The register and instruction enums
#define GET_REGINFO_ENUM
#include "R88GenRegisterInfo.inc"

#define GET_INSTRINFO_ENUM
#define GET_INSTRINFO_MC_HELPER_DECLS
#include "R88GenInstrInfo.inc"

#define GET_SUBTARGETINFO_ENUM
#include "R88GenSubtargetInfo.inc"

#endif
