//===--- R88.h - Declare Rocket88 target feature support --------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The Rocket88's C types, as r88-backends' docs/ABI.md defines them: 16-bit
// int and pointers, unsigned char, every alignment 1.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_CLANG_LIB_BASIC_TARGETS_R88_H
#define LLVM_CLANG_LIB_BASIC_TARGETS_R88_H

#include "clang/Basic/TargetInfo.h"
#include "clang/Basic/TargetOptions.h"
#include "llvm/Support/Compiler.h"
#include "llvm/TargetParser/Triple.h"

namespace clang {
namespace targets {

class LLVM_LIBRARY_VISIBILITY R88TargetInfo : public TargetInfo {

public:
  R88TargetInfo(const llvm::Triple &Triple, const TargetOptions &Opts);

  void getTargetDefines(const LangOptions &Opts,
                        MacroBuilder &Builder) const override;

  llvm::SmallVector<Builtin::InfosShard> getTargetBuiltins() const override {
    return {};
  }

  bool allowsLargerPreferedTypeAlignment() const override { return false; }

  // __far pointers, address_space(1), are 32-bit linear addresses
  uint64_t getPointerWidthV(LangAS AS) const override {
    return isTargetAddressSpace(AS) && toTargetAddressSpace(AS) == 1
               ? 32
               : PointerWidth;
  }
  uint64_t getPointerAlignV(LangAS AS) const override { return 8; }

  bool hasFeature(StringRef Feature) const override {
    return Feature == "r88";
  }

  bool isValidCPUName(StringRef Name) const override {
    return Name == "rocket88";
  }
  bool setCPU(StringRef Name) override {
    return isValidCPUName(Name);
  }

  ArrayRef<const char *> getGCCRegNames() const override;
  ArrayRef<TargetInfo::GCCRegAlias> getGCCRegAliases() const override {
    return {};
  }

  // As in GCC: "a" is A, "x" is BC, DD or EE (C for a byte), and "r" is a
  // pseudo-register
  bool validateAsmConstraint(const char *&Name,
                             TargetInfo::ConstraintInfo &Info) const override {
    switch (*Name) {
    case 'a':
    case 'x':
      Info.setAllowsRegister();
      return true;
    default:
      return false;
    }
  }

  std::string_view getClobbers() const override { return ""; }

  BuiltinVaListKind getBuiltinVaListKind() const override {
    return TargetInfo::CharPtrBuiltinVaList;
  }
};

} // namespace targets
} // namespace clang

#endif // LLVM_CLANG_LIB_BASIC_TARGETS_R88_H
