//===-- R88TargetMachine.cpp - Rocket88 target machine --------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Code generation is GlobalISel's: IRTranslator, Legalizer, RegBankSelect
// and InstructionSelect, then register allocation and frame lowering. The
// pseudo-instructions are expanded by R88AsmPrinter.
//
//===----------------------------------------------------------------------===//

#include "R88TargetMachine.h"
#include "R88.h"
#include "R88MachineFunctionInfo.h"
#include "R88StaticFrame.h"
#include "TargetInfo/R88TargetInfo.h"
#include "llvm/CodeGen/GlobalISel/IRTranslator.h"
#include "llvm/CodeGen/GlobalISel/InstructionSelect.h"
#include "llvm/CodeGen/GlobalISel/Legalizer.h"
#include "llvm/CodeGen/GlobalISel/RegBankSelect.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"
#include "llvm/CodeGen/TargetLoweringObjectFileImpl.h"
#include "llvm/CodeGen/TargetPassConfig.h"
#include "llvm/InitializePasses.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/CommandLine.h"

using namespace llvm;

cl::opt<bool> llvm::R88StaticFrames(
    "r88-static-frames", cl::Hidden,
    cl::desc("Use linker-placed static frames for non-recursive functions"),
    cl::init(false));

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void LLVMInitializeR88Target() {
  RegisterTargetMachine<R88TargetMachine> X(getTheR88Target());
  PassRegistry &PR = *PassRegistry::getPassRegistry();
  initializeGlobalISel(PR);
  initializeR88AsmPrinterPass(PR);
}

R88TargetMachine::R88TargetMachine(const Target &T, const Triple &TT,
                                   StringRef CPU, StringRef FS,
                                   const TargetOptions &Options,
                                   std::optional<Reloc::Model> RM,
                                   std::optional<CodeModel::Model> CM,
                                   CodeGenOptLevel OL, bool JIT)
    : CodeGenTargetMachineImpl(T, TT.computeDataLayout(), TT, CPU, FS, Options,
                               RM.value_or(Reloc::Static),
                               getEffectiveCodeModel(CM, CodeModel::Small), OL),
      TLOF(std::make_unique<TargetLoweringObjectFileELF>()),
      Subtarget(TT, CPU, FS, *this) {
  initAsmInfo();
  setGlobalISel(true);
  setGlobalISelAbort(GlobalISelAbortMode::Enable);
  // Each function in its own .text.<fn>, which the bank packer places
  // (ABI.md 5); data too, so that ld drops what is unused
  this->Options.FunctionSections = true;
  this->Options.DataSections = true;
}

R88TargetMachine::~R88TargetMachine() = default;

MachineFunctionInfo *R88TargetMachine::createMachineFunctionInfo(
    BumpPtrAllocator &Allocator, const Function &F,
    const TargetSubtargetInfo *STI) const {
  return R88MachineFunctionInfo::create<R88MachineFunctionInfo>(Allocator, F,
                                                                STI);
}

namespace {
// Debug values that the legalizer left on a value it split up (a 32- or
// 64-bit one, whose definition is gone) become undefined ones: no register
// bank is that wide, and RegBankSelect would fail on them.
class R88DebugValueCleanup : public MachineFunctionPass {
public:
  static char ID;
  R88DebugValueCleanup() : MachineFunctionPass(ID) {}
  StringRef getPassName() const override {
    return "R88 debug values on split values";
  }
  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.setPreservesCFG();
    MachineFunctionPass::getAnalysisUsage(AU);
  }
  bool runOnMachineFunction(MachineFunction &MF) override {
    MachineRegisterInfo &MRI = MF.getRegInfo();
    bool Changed = false;
    for (MachineBasicBlock &MBB : MF)
      for (MachineInstr &MI : MBB) {
        if (!MI.isDebugValue())
          continue;
        for (MachineOperand &MO : MI.debug_operands()) {
          if (!MO.isReg() || !MO.getReg().isVirtual())
            continue;
          LLT Ty = MRI.getType(MO.getReg());
          if (!MRI.getVRegDef(MO.getReg()) ||
              (Ty.isValid() && Ty.getSizeInBits() > 16)) {
            MO.setReg(Register());
            Changed = true;
          }
        }
      }
    return Changed;
  }
};
char R88DebugValueCleanup::ID = 0;

class R88PassConfig : public TargetPassConfig {
public:
  R88PassConfig(R88TargetMachine &TM, PassManagerBase &PM)
      : TargetPassConfig(TM, PM) {}

  void addIRPasses() override {
    addPass(createR88LowerFarPass());
    TargetPassConfig::addIRPasses();
  }
  bool addIRTranslator() override {
    addPass(new IRTranslator(getOptLevel()));
    return false;
  }
  bool addLegalizeMachineIR() override {
    addPass(new Legalizer());
    return false;
  }
  bool addRegBankSelect() override {
    addPass(new R88DebugValueCleanup());
    addPass(new RegBankSelect());
    return false;
  }
  bool addGlobalInstructionSelect() override {
    addPass(new InstructionSelect(getOptLevel()));
    return false;
  }
};
} // namespace

TargetPassConfig *R88TargetMachine::createPassConfig(PassManagerBase &PM) {
  return new R88PassConfig(*this, PM);
}
