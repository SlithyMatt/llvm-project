//===-- R88LegalizerInfo.h - Rocket88 legalization -------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_R88_GISEL_R88LEGALIZERINFO_H
#define LLVM_LIB_TARGET_R88_GISEL_R88LEGALIZERINFO_H

#include "llvm/CodeGen/GlobalISel/LegalizerInfo.h"

namespace llvm {

class R88Subtarget;

class R88LegalizerInfo : public LegalizerInfo {
public:
  R88LegalizerInfo(const R88Subtarget &ST);

  bool legalizeIntrinsic(LegalizerHelper &Helper,
                         MachineInstr &MI) const override;
  bool legalizeCustom(LegalizerHelper &Helper, MachineInstr &MI,
                      LostDebugLocObserver &LocObserver) const override;
};

} // namespace llvm

#endif
