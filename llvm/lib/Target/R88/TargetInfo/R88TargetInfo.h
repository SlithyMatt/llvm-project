//===-- R88TargetInfo.h - Rocket88 target information -----------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_R88_TARGETINFO_R88TARGETINFO_H
#define LLVM_LIB_TARGET_R88_TARGETINFO_R88TARGETINFO_H

namespace llvm {
class Target;
Target &getTheR88Target();
} // namespace llvm

#endif
