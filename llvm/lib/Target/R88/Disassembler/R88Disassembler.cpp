//===-- R88Disassembler.cpp - Rocket88 disassembler -----------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/R88MCTargetDesc.h"
#include "TargetInfo/R88TargetInfo.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCDecoder.h"
#include "llvm/MC/MCDecoderOps.h"
#include "llvm/MC/MCDisassembler/MCDisassembler.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/MathExtras.h"

using namespace llvm;
using namespace llvm::MCD;

#define DEBUG_TYPE "r88-disassembler"

using DecodeStatus = MCDisassembler::DecodeStatus;

namespace {
class R88Disassembler : public MCDisassembler {
public:
  R88Disassembler(const MCSubtargetInfo &STI, MCContext &Ctx)
      : MCDisassembler(STI, Ctx) {}

  DecodeStatus getInstruction(MCInst &MI, uint64_t &Size,
                              ArrayRef<uint8_t> Bytes, uint64_t Address,
                              raw_ostream &CStream) const override;
};

// Each opcode's size, and whether it is an undocumented NOP
struct OpcodeInfo {
  uint8_t Size, NopAlt;
};
const OpcodeInfo Opcodes[256] = {
#include "../R88OpcodeInfo.inc"
};
} // namespace

static DecodeStatus decodeBrTarget8(MCInst &MI, uint64_t Imm, int64_t Address,
                                    const MCDisassembler *Decoder) {
  MI.addOperand(MCOperand::createImm(SignExtend64<8>(Imm)));
  return MCDisassembler::Success;
}

#include "R88GenDisassemblerTables.inc"

DecodeStatus R88Disassembler::getInstruction(MCInst &MI, uint64_t &Size,
                                             ArrayRef<uint8_t> Bytes,
                                             uint64_t Address,
                                             raw_ostream &CStream) const {
  if (Bytes.empty()) {
    Size = 0;
    return Fail;
  }
  const OpcodeInfo &Info = Opcodes[Bytes[0]];
  if (Bytes.size() < Info.Size) {
    Size = Bytes.size();
    return Fail;
  }
  Size = Info.Size;
  uint64_t Insn = 0;
  for (unsigned I = 0; I != Info.Size; ++I)
    Insn |= uint64_t(Bytes[I]) << (8 * I);

  if (Info.NopAlt) {
    MI.setOpcode(Info.Size == 1   ? R88::NOP_ALT1
                 : Info.Size == 2 ? R88::NOP_ALT2
                                  : R88::NOP_ALT3);
    MI.addOperand(MCOperand::createImm(Insn));
    return Success;
  }
  switch (Info.Size) {
  case 1:
    return decodeInstruction(DecoderTableR888, MI, Insn, Address, this, STI);
  case 2:
    return decodeInstruction(DecoderTableR8816, MI, Insn, Address, this, STI);
  default:
    return decodeInstruction(DecoderTableR8824, MI, Insn, Address, this, STI);
  }
}

static MCDisassembler *createR88Disassembler(const Target &T,
                                             const MCSubtargetInfo &STI,
                                             MCContext &Ctx) {
  return new R88Disassembler(STI, Ctx);
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeR88Disassembler() {
  TargetRegistry::RegisterMCDisassembler(getTheR88Target(),
                                         createR88Disassembler);
}
