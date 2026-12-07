//===-- R88MCTargetDesc.cpp - Rocket88 target descriptions ----------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "R88MCTargetDesc.h"
#include "R88InstPrinter.h"
#include "R88MCAsmInfo.h"
#include "TargetInfo/R88TargetInfo.h"
#include "llvm/MC/MCDwarf.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrAnalysis.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"

using namespace llvm;

#define GET_INSTRINFO_MC_DESC
#define ENABLE_INSTR_PREDICATE_VERIFIER
#include "R88GenInstrInfo.inc"

#define GET_SUBTARGETINFO_MC_DESC
#include "R88GenSubtargetInfo.inc"

#define GET_REGINFO_MC_DESC
#include "R88GenRegisterInfo.inc"

static const R88::ZeroForm ZeroForms[] = {
#include "R88ZeroForms.inc"
};

const R88::ZeroForm *R88::getZeroForm(unsigned Opcode) {
  for (const ZeroForm &Z : ZeroForms)
    if (Z.Imm == Opcode || Z.Zero == Opcode || Z.Relax == Opcode)
      return &Z;
  return nullptr;
}

static MCInstrInfo *createR88MCInstrInfo() {
  MCInstrInfo *X = new MCInstrInfo();
  InitR88MCInstrInfo(X);
  return X;
}

static MCRegisterInfo *createR88MCRegisterInfo(const Triple &TT) {
  MCRegisterInfo *X = new MCRegisterInfo();
  InitR88MCRegisterInfo(X, R88::PC);
  return X;
}

static MCAsmInfo *createR88MCAsmInfo(const MCRegisterInfo &MRI,
                                     const Triple &TT,
                                     const MCTargetOptions &Options) {
  MCAsmInfo *MAI = new R88MCAsmInfo(TT, Options);
  // At entry the CFA is SP + 2, the value SP had before the JSR, and the
  // return address is at CFA - 2 (docs/ABI.md section 6)
  MAI->addInitialFrameState(MCCFIInstruction::cfiDefCfa(
      nullptr, MRI.getDwarfRegNum(R88::SP, true), 2));
  MAI->addInitialFrameState(MCCFIInstruction::createOffset(
      nullptr, MRI.getDwarfRegNum(R88::PC, true), -2));
  return MAI;
}

static MCSubtargetInfo *createR88MCSubtargetInfo(const Triple &TT,
                                                 StringRef CPU, StringRef FS) {
  if (CPU.empty())
    CPU = "rocket88";
  return createR88MCSubtargetInfoImpl(TT, CPU, /*TuneCPU=*/CPU, FS);
}

static MCInstPrinter *createR88MCInstPrinter(const Triple &T,
                                             unsigned SyntaxVariant,
                                             const MCAsmInfo &MAI,
                                             const MCInstrInfo &MII,
                                             const MCRegisterInfo &MRI) {
  return SyntaxVariant == 0 ? new R88InstPrinter(MAI, MII, MRI) : nullptr;
}

namespace {
/// Branch and call targets, for llvm-objdump
class R88MCInstrAnalysis : public MCInstrAnalysis {
public:
  explicit R88MCInstrAnalysis(const MCInstrInfo *Info)
      : MCInstrAnalysis(Info) {}

  bool evaluateBranch(const MCInst &Inst, uint64_t Addr, uint64_t Size,
                      uint64_t &Target) const override {
    const MCInstrDesc &Desc = Info->get(Inst.getOpcode());
    if (Desc.getNumOperands() != 1 || !Inst.getOperand(0).isImm())
      return false;
    switch (Desc.operands()[0].OperandType) {
    case MCOI::OPERAND_PCREL:
      if (Size == 2) // A relative branch: from the next instruction
        Target = (Addr + Size + Inst.getOperand(0).getImm()) & 0xffff;
      else // JMP and JSR: absolute
        Target = Inst.getOperand(0).getImm() & 0xffff;
      return true;
    default:
      return false;
    }
  }
};
} // namespace

static MCInstrAnalysis *createR88MCInstrAnalysis(const MCInstrInfo *Info) {
  return new R88MCInstrAnalysis(Info);
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void LLVMInitializeR88TargetMC() {
  Target &T = getTheR88Target();
  TargetRegistry::RegisterMCAsmInfo(T, createR88MCAsmInfo);
  TargetRegistry::RegisterMCInstrInfo(T, createR88MCInstrInfo);
  TargetRegistry::RegisterMCRegInfo(T, createR88MCRegisterInfo);
  TargetRegistry::RegisterMCSubtargetInfo(T, createR88MCSubtargetInfo);
  TargetRegistry::RegisterMCInstPrinter(T, createR88MCInstPrinter);
  TargetRegistry::RegisterMCCodeEmitter(T, createR88MCCodeEmitter);
  TargetRegistry::RegisterMCAsmBackend(T, createR88AsmBackend);
  TargetRegistry::RegisterMCInstrAnalysis(T, createR88MCInstrAnalysis);
}
