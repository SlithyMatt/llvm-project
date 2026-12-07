//===--- R88.cpp - Rocket88 ToolChain Implementations -----------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "R88.h"
#include "clang/Driver/CommonArgs.h"
#include "clang/Driver/Compilation.h"
#include "clang/Driver/Driver.h"
#include "clang/Driver/InputInfo.h"
#include "clang/Options/Options.h"
#include "llvm/Option/ArgList.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/Path.h"

using namespace clang::driver;
using namespace clang::driver::toolchains;
using namespace clang::driver::tools;
using namespace clang;
using namespace llvm::opt;

namespace {
struct Board {
  const char *Name;
  const char *Macro;
  bool Banked; // r88-bank knows its code banks
};
const Board Boards[] = {
    {"misterocket", "__MISTEROCKET__", true},
    {"r88computer", "__R88COMPUTER__", false},
    {"rom", "__R88ROM__", false},
};

const Board *findBoard(StringRef Name) {
  for (const Board &B : Boards)
    if (Name == B.Name)
      return &B;
  return nullptr;
}
} // namespace

R88ToolChain::R88ToolChain(const Driver &D, const llvm::Triple &Triple,
                           const ArgList &Args)
    : Generic_ELF(D, Triple, Args) {
  SmallString<128> Lib(computeSysRoot());
  llvm::sys::path::append(Lib, "lib");
  getFilePaths().push_back(std::string(Lib));
  // r88-elf-ld from beside clang, the sysroot's bin/, or PATH
  getProgramPaths().push_back(D.Dir);
  SmallString<128> Bin(computeSysRoot());
  llvm::sys::path::append(Bin, "bin");
  getProgramPaths().push_back(std::string(Bin));
}

std::string R88ToolChain::computeSysRoot() const {
  if (!getDriver().SysRoot.empty())
    return getDriver().SysRoot;
  SmallString<128> Dir(getDriver().Dir);
  llvm::sys::path::append(Dir, "..", "r88-elf");
  return std::string(Dir);
}

StringRef R88ToolChain::getBoard(const ArgList &Args) const {
  const Arg *A = Args.getLastArg(options::OPT_mboard_EQ);
  if (!A)
    return "misterocket";
  StringRef Name = A->getValue();
  if (!findBoard(Name)) {
    getDriver().Diag(diag::err_drv_invalid_value)
        << A->getAsString(Args) << Name;
    return "";
  }
  return Name;
}

void R88ToolChain::AddClangSystemIncludeArgs(const ArgList &DriverArgs,
                                             ArgStringList &CC1Args) const {
  if (DriverArgs.hasArg(options::OPT_nostdinc))
    return;
  if (!DriverArgs.hasArg(options::OPT_nobuiltininc)) {
    SmallString<128> Dir(getDriver().ResourceDir);
    llvm::sys::path::append(Dir, "include");
    addSystemInclude(DriverArgs, CC1Args, Dir.str());
  }
  if (DriverArgs.hasArg(options::OPT_nostdlibinc))
    return;
  SmallString<128> Dir(computeSysRoot());
  llvm::sys::path::append(Dir, "include");
  addSystemInclude(DriverArgs, CC1Args, Dir.str());
}

void R88ToolChain::addClangTargetOptions(const ArgList &DriverArgs,
                                         ArgStringList &CC1Args, BoundArch BA,
                                         Action::OffloadKind) const {
  if (const Board *B = findBoard(getBoard(DriverArgs))) {
    CC1Args.push_back("-D");
    CC1Args.push_back(B->Macro);
  }
}

Tool *R88ToolChain::buildLinker() const { return new tools::r88::Linker(*this); }

void r88::Linker::ConstructJob(Compilation &C, const JobAction &JA,
                               const InputInfo &Output,
                               const InputInfoList &Inputs, const ArgList &Args,
                               const char *LinkingOutput) const {
  const auto &TC = static_cast<const R88ToolChain &>(getToolChain());
  const Driver &D = TC.getDriver();
  const Board *B = findBoard(TC.getBoard(Args));
  if (!B)
    return;
  bool Relocatable = Args.hasArg(options::OPT_r);
  bool GC = !Relocatable; // -Wl,--no-gc-sections undoes it
  SmallString<128> Sysroot(TC.computeSysRoot());
  auto InSysroot = [&](std::initializer_list<StringRef> Parts) {
    SmallString<128> P(Sysroot);
    for (StringRef Part : Parts)
      llvm::sys::path::append(P, Part);
    return Args.MakeArgString(P);
  };

  // What ld links, in order, which r88-bank must also see
  ArgStringList Files;
  if (!Args.hasArg(options::OPT_nostdlib, options::OPT_nostartfiles) &&
      !Relocatable)
    Files.push_back(InSysroot({"lib", "crt0.o"}));
  Args.AddAllArgs(Files, options::OPT_L);
  TC.AddFilePathLibArgs(Args, Files);
  AddLinkerInputs(TC, Inputs, Args, Files, JA);
  if (!Args.hasArg(options::OPT_nostdlib, options::OPT_nodefaultlibs) &&
      !Relocatable)
    Files.push_back("-lr88rt");

  // The linker script: the user's, or the board's, or r88-bank's
  const char *Script = nullptr;
  if (!Relocatable && !Args.hasArg(options::OPT_T)) {
    const char *BSPDir = InSysroot({"lib", "bsp"});
    Script = Args.MakeArgString(Twine(BSPDir) + "/" + B->Name + "/" +
                                B->Name + ".ld");
    SmallString<128> PackerPath(BSPDir);
    llvm::sys::path::append(PackerPath, "r88-bank");
    if (B->Banked && llvm::sys::fs::can_execute(PackerPath)) {
      Script = C.addTempFile(
          Args.MakeArgString(D.GetTemporaryPath("r88-bank", "ld")));
      ArgStringList BankArgs = {"--board", B->Name, "-o", Script};
      if (GC)
        BankArgs.push_back("--gc-sections");
      for (const Arg *A : Args.filtered(options::OPT_u)) {
        BankArgs.push_back("-u");
        BankArgs.push_back(A->getValue());
      }
      BankArgs.append(Files.begin(), Files.end());
      C.addCommand(std::make_unique<Command>(
          JA, this->Packer, ResponseFileSupport::None(),
          Args.MakeArgString(PackerPath), BankArgs, Inputs, Output));
    }
  }

  ArgStringList CmdArgs;
  if (GC)
    CmdArgs.push_back("--gc-sections");
  if (Relocatable)
    CmdArgs.push_back("-r");
  Args.addAllArgs(CmdArgs, {options::OPT_s, options::OPT_t, options::OPT_u,
                            options::OPT_T});
  if (Script) {
    CmdArgs.push_back("-T");
    CmdArgs.push_back(Script);
  }
  CmdArgs.append(Files.begin(), Files.end());
  CmdArgs.push_back("-o");
  CmdArgs.push_back(Output.getFilename());
  C.addCommand(std::make_unique<Command>(
      JA, *this, ResponseFileSupport::AtFileCurCP(),
      Args.MakeArgString(TC.GetLinkerPath()), CmdArgs, Inputs, Output));
}
