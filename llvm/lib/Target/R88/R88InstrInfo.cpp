//===-- R88InstrInfo.cpp - Rocket88 instruction information ---------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "R88InstrInfo.h"
#include "R88.h"
#include "R88Subtarget.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineMemOperand.h"
#include "llvm/IR/InstrTypes.h"

using namespace llvm;

#define GET_INSTRINFO_CTOR_DTOR
#include "R88GenInstrInfo.inc"

R88InstrInfo::R88InstrInfo(const R88Subtarget &STI)
    : R88GenInstrInfo(STI, RI, R88::ADJCALLSTACKDOWN, R88::ADJCALLSTACKUP),
      RI() {}

void R88InstrInfo::copyPhysReg(MachineBasicBlock &MBB,
                               MachineBasicBlock::iterator I,
                               const DebugLoc &DL, Register DestReg,
                               Register SrcReg, bool KillSrc,
                               bool RenamableDest, bool RenamableSrc) const {
  bool Wide = R88::AnyR16RegClass.contains(DestReg);
  assert(Wide == R88::AnyR16RegClass.contains(SrcReg) && "copy between sizes");
  BuildMI(MBB, I, DL, get(Wide ? R88::MOV16 : R88::MOV8), DestReg)
      .addReg(SrcReg, getKillRegState(KillSrc));
}

static MachineMemOperand *frameMemOperand(MachineBasicBlock &MBB, int FI,
                                          MachineMemOperand::Flags F) {
  MachineFunction &MF = *MBB.getParent();
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  return MF.getMachineMemOperand(MachinePointerInfo::getFixedStack(MF, FI), F,
                                 MFI.getObjectSize(FI),
                                 MFI.getObjectAlign(FI));
}

void R88InstrInfo::storeRegToStackSlot(MachineBasicBlock &MBB,
                                       MachineBasicBlock::iterator MI,
                                       Register SrcReg, bool isKill, int FI,
                                       const TargetRegisterClass *RC,
                                       Register VReg,
                                       MachineInstr::MIFlag Flags) const {
  bool Wide = RI.getRegSizeInBits(*RC) == 16;
  BuildMI(MBB, MI, DebugLoc(), get(Wide ? R88::ST16F : R88::ST8F))
      .addReg(SrcReg, getKillRegState(isKill))
      .addFrameIndex(FI)
      .addImm(0)
      .addMemOperand(frameMemOperand(MBB, FI, MachineMemOperand::MOStore))
      .setMIFlag(Flags);
}

void R88InstrInfo::loadRegFromStackSlot(MachineBasicBlock &MBB,
                                        MachineBasicBlock::iterator MI,
                                        Register DestReg, int FI,
                                        const TargetRegisterClass *RC,
                                        Register VReg, unsigned SubReg,
                                        MachineInstr::MIFlag Flags) const {
  bool Wide = RI.getRegSizeInBits(*RC) == 16;
  BuildMI(MBB, MI, DebugLoc(), get(Wide ? R88::LD16F : R88::LD8F), DestReg)
      .addFrameIndex(FI)
      .addImm(0)
      .addMemOperand(frameMemOperand(MBB, FI, MachineMemOperand::MOLoad))
      .setMIFlag(Flags);
}

// Branches: BR (unconditional); BRCC8, BRCC16, BRNZ and BRZ (conditional).
// The condition is the opcode, then the operands before the target.
static bool isCondBranch(unsigned Opc) {
  return Opc == R88::BRCC8 || Opc == R88::BRCC16 || Opc == R88::BRNZ ||
         Opc == R88::BRZ;
}

bool R88InstrInfo::analyzeBranch(MachineBasicBlock &MBB,
                                 MachineBasicBlock *&TBB,
                                 MachineBasicBlock *&FBB,
                                 SmallVectorImpl<MachineOperand> &Cond,
                                 bool AllowModify) const {
  MachineBasicBlock::iterator I = MBB.getLastNonDebugInstr();
  if (I == MBB.end() || !isUnpredicatedTerminator(*I))
    return false; // Falls through
  // An unconditional branch, perhaps after a conditional one
  if (I->getOpcode() == R88::BR) {
    MachineBasicBlock *Target = I->getOperand(0).getMBB();
    if (I == MBB.begin() || !isUnpredicatedTerminator(*std::prev(I))) {
      TBB = Target;
      return false;
    }
    MachineBasicBlock::iterator J = std::prev(I);
    if (!isCondBranch(J->getOpcode()) ||
        (J != MBB.begin() && isUnpredicatedTerminator(*std::prev(J))))
      return true;
    TBB = J->getOperand(J->getNumExplicitOperands() - 1).getMBB();
    FBB = Target;
    Cond.push_back(MachineOperand::CreateImm(J->getOpcode()));
    for (unsigned N = 0; N + 1 < J->getNumExplicitOperands(); ++N)
      Cond.push_back(J->getOperand(N));
    return false;
  }
  if (!isCondBranch(I->getOpcode()) ||
      (I != MBB.begin() && isUnpredicatedTerminator(*std::prev(I))))
    return true;
  TBB = I->getOperand(I->getNumExplicitOperands() - 1).getMBB();
  Cond.push_back(MachineOperand::CreateImm(I->getOpcode()));
  for (unsigned N = 0; N + 1 < I->getNumExplicitOperands(); ++N)
    Cond.push_back(I->getOperand(N));
  return false;
}

unsigned R88InstrInfo::removeBranch(MachineBasicBlock &MBB,
                                    int *BytesRemoved) const {
  unsigned Count = 0;
  MachineBasicBlock::iterator I = MBB.end();
  while (I != MBB.begin()) {
    --I;
    if (I->isDebugInstr())
      continue;
    if (I->getOpcode() != R88::BR && !isCondBranch(I->getOpcode()))
      break;
    I->eraseFromParent();
    I = MBB.end();
    ++Count;
  }
  if (BytesRemoved)
    *BytesRemoved = 0;
  return Count;
}

unsigned R88InstrInfo::insertBranch(MachineBasicBlock &MBB,
                                    MachineBasicBlock *TBB,
                                    MachineBasicBlock *FBB,
                                    ArrayRef<MachineOperand> Cond,
                                    const DebugLoc &DL, int *BytesAdded) const {
  if (BytesAdded)
    *BytesAdded = 0;
  if (Cond.empty()) {
    BuildMI(&MBB, DL, get(R88::BR)).addMBB(TBB);
    return 1;
  }
  MachineInstrBuilder MIB = BuildMI(&MBB, DL, get(Cond[0].getImm()));
  for (const MachineOperand &MO : Cond.drop_front())
    MIB.add(MO);
  MIB.addMBB(TBB);
  if (!FBB)
    return 1;
  BuildMI(&MBB, DL, get(R88::BR)).addMBB(FBB);
  return 2;
}

bool R88InstrInfo::reverseBranchCondition(
    SmallVectorImpl<MachineOperand> &Cond) const {
  switch (Cond[0].getImm()) {
  case R88::BRNZ:
    Cond[0].setImm(R88::BRZ);
    return false;
  case R88::BRZ:
    Cond[0].setImm(R88::BRNZ);
    return false;
  default: // BRCC8, BRCC16: a, b, cc
    Cond[3].setImm(CmpInst::getInversePredicate(
        static_cast<CmpInst::Predicate>(Cond[3].getImm())));
    return false;
  }
}
