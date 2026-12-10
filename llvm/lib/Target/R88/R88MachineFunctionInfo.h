//===-- R88MachineFunctionInfo.h - Rocket88 function info ------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_R88_R88MACHINEFUNCTIONINFO_H
#define LLVM_LIB_TARGET_R88_R88MACHINEFUNCTIONINFO_H

#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/IR/Function.h"

namespace llvm {

class R88MachineFunctionInfo : public MachineFunctionInfo {
  // A variadic function's first variadic argument, on the stack
  int VarArgsFrameIndex = 0;
  // The sret argument, which the function returns in BC (docs/ABI.md 3.3)
  Register SRetReg;
  std::string FrameSymbolName;

public:
  R88MachineFunctionInfo(const Function &F, const TargetSubtargetInfo *STI)
      : FrameSymbolName(".Lr88_frame_" + utohexstr(F.getGUIDOrFallback())) {}

  MachineFunctionInfo *
  clone(BumpPtrAllocator &Allocator, MachineFunction &DestMF,
        const DenseMap<MachineBasicBlock *, MachineBasicBlock *> &Src2DstMBB)
      const override {
    return DestMF.cloneInfo<R88MachineFunctionInfo>(*this);
  }

  int getVarArgsFrameIndex() const { return VarArgsFrameIndex; }
  void setVarArgsFrameIndex(int FI) { VarArgsFrameIndex = FI; }
  Register getSRetReg() const { return SRetReg; }
  void setSRetReg(Register R) { SRetReg = R; }
  StringRef getFrameSymbolName() const { return FrameSymbolName; }
};

} // namespace llvm

#endif
