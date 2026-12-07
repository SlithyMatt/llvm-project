//===-- R88RegisterBankInfo.cpp - Rocket88 register banks -----------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// One bank holds everything, so every operand maps to it.
//
//===----------------------------------------------------------------------===//

#include "R88RegisterBankInfo.h"
#include "MCTargetDesc/R88MCTargetDesc.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"
#include "llvm/CodeGen/RegisterBank.h"
#include "llvm/CodeGen/TargetOpcodes.h"
#include "llvm/CodeGen/TargetRegisterInfo.h"

#define GET_TARGET_REGBANK_IMPL
#include "R88GenRegisterBank.inc"

using namespace llvm;

R88RegisterBankInfo::R88RegisterBankInfo(const TargetRegisterInfo &TRI) {}

const RegisterBank &
R88RegisterBankInfo::getRegBankFromRegClass(const TargetRegisterClass &RC,
                                            LLT Ty) const {
  return getRegBank(R88::AnyRegBankID);
}

const RegisterBankInfo::InstructionMapping &
R88RegisterBankInfo::getInstrMapping(const MachineInstr &MI) const {
  if (!isPreISelGenericOpcode(MI.getOpcode()) ||
      MI.getOpcode() == TargetOpcode::G_PHI) {
    const InstructionMapping &Mapping = getInstrMappingImpl(MI);
    if (Mapping.isValid())
      return Mapping;
  }
  const MachineRegisterInfo &MRI = MI.getMF()->getRegInfo();
  SmallVector<const ValueMapping *, 8> Ops(MI.getNumOperands(), nullptr);
  for (unsigned I = 0, E = MI.getNumOperands(); I != E; ++I) {
    const MachineOperand &MO = MI.getOperand(I);
    if (!MO.isReg() || !MO.getReg())
      continue;
    LLT Ty = MRI.getType(MO.getReg());
    if (!Ty.isValid())
      continue;
    Ops[I] = &getValueMapping(0, Ty.getSizeInBits(),
                              getRegBank(R88::AnyRegBankID));
  }
  return getInstructionMapping(DefaultMappingID, /*Cost=*/1,
                               getOperandsMapping(Ops), MI.getNumOperands());
}
