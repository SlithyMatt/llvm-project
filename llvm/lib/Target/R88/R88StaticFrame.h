//===-- R88StaticFrame.h - Static frame options and symbols -----*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_R88_R88STATICFRAME_H
#define LLVM_LIB_TARGET_R88_R88STATICFRAME_H

#include "llvm/ADT/StringExtras.h"
#include "llvm/IR/Function.h"
#include "llvm/Support/CommandLine.h"

namespace llvm {

extern cl::opt<bool> R88StaticFrames;

inline std::string getR88FrameSymbolName(const Function &F) {
  return ".Lr88_frame_" + utohexstr(F.getGUIDOrFallback());
}

inline std::string getR88FrameSectionName(const Function &F) {
  return ".r88.frame." + utohexstr(F.getGUIDOrFallback());
}

} // namespace llvm

#endif
