//===--- R88.h - Rocket88 ToolChain Implementations -------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_CLANG_LIB_DRIVER_TOOLCHAINS_R88_H
#define LLVM_CLANG_LIB_DRIVER_TOOLCHAINS_R88_H

#include "Gnu.h"
#include "clang/Driver/Tool.h"
#include "clang/Driver/ToolChain.h"

namespace clang {
namespace driver {
namespace toolchains {

// Rocket88: -mboard= picks the board (misterocket, r88computer or rom). The
// sysroot, <clang's directory>/../r88-elf by default, holds include/,
// lib/crt0.o, lib/libr88rt.a and lib/bsp/ (the linker scripts and the bank
// packer, r88-bank, laid out as in r88-backends' bsp/).
class LLVM_LIBRARY_VISIBILITY R88ToolChain : public Generic_ELF {
public:
  R88ToolChain(const Driver &D, const llvm::Triple &Triple,
               const llvm::opt::ArgList &Args);

  void
  AddClangSystemIncludeArgs(const llvm::opt::ArgList &DriverArgs,
                            llvm::opt::ArgStringList &CC1Args) const override;
  void addClangTargetOptions(const llvm::opt::ArgList &DriverArgs,
                             llvm::opt::ArgStringList &CC1Args, BoundArch BA,
                             Action::OffloadKind) const override;

  bool IsIntegratedAssemblerDefault() const override { return true; }
  bool isPICDefault() const override { return false; }
  bool isPIEDefault(const llvm::opt::ArgList &Args) const override {
    return false;
  }
  bool isPICDefaultForced() const override { return false; }
  bool SupportsProfiling() const override { return false; }
  const char *getDefaultLinker() const override { return "r88-elf-ld"; }
  UnwindLibType
  GetUnwindLibType(const llvm::opt::ArgList &Args) const override {
    return UNW_None;
  }

  std::string computeSysRoot() const override;

  // The board -mboard= names, or "" (after a diagnostic) if it isn't one
  StringRef getBoard(const llvm::opt::ArgList &Args) const;

protected:
  Tool *buildLinker() const override;
};

} // end namespace toolchains

namespace tools {
namespace r88 {

// The bank packer, which the linker job runs first; a Tool of its own so
// that its failures are reported as its own
class LLVM_LIBRARY_VISIBILITY BankPacker final : public Tool {
public:
  BankPacker(const ToolChain &TC) : Tool("r88::BankPacker", "r88-bank", TC) {}
  bool hasIntegratedCPP() const override { return false; }
  void ConstructJob(Compilation &C, const JobAction &JA,
                    const InputInfo &Output, const InputInfoList &Inputs,
                    const llvm::opt::ArgList &TCArgs,
                    const char *LinkingOutput) const override {}
};

// Links with r88-elf-ld. For a board with code banks, r88-bank first writes
// the linker script: the board's flat script if the program fits, a banked
// one if not.
class LLVM_LIBRARY_VISIBILITY Linker final : public Tool {
  BankPacker Packer;

public:
  Linker(const ToolChain &TC)
      : Tool("r88::Linker", "r88-elf-ld", TC), Packer(TC) {}
  bool hasIntegratedCPP() const override { return false; }
  bool isLinkJob() const override { return true; }
  void ConstructJob(Compilation &C, const JobAction &JA,
                    const InputInfo &Output, const InputInfoList &Inputs,
                    const llvm::opt::ArgList &TCArgs,
                    const char *LinkingOutput) const override;
};

} // end namespace r88
} // end namespace tools
} // end namespace driver
} // end namespace clang

#endif // LLVM_CLANG_LIB_DRIVER_TOOLCHAINS_R88_H
