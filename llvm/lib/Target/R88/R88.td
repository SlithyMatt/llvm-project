//===-- R88.td - Describe the Rocket88 target machine ------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The ROCKET88 8-bit CPU (https://github.com/SlithyMatt/rocket88). The ABI
// and ELF format are r88-backends' docs/ABI.md and docs/ELF.md.
//
//===----------------------------------------------------------------------===//

include "llvm/Target/Target.td"

include "R88RegisterInfo.td"
include "R88InstrInfo.td"
include "R88CallingConv.td"
include "GISel/R88RegisterBanks.td"

def R88InstrInfo : InstrInfo;

// The standard pseudos' pointer operands are 16-bit pseudo-registers
defm : RemapAllTargetPseudoPointerOperands<Imag16>;

// The base ISA. ISA extensions become features (docs/DESIGN.md 6.6).
def : ProcessorModel<"rocket88", NoSchedModel, []>;
def : ProcessorModel<"generic", NoSchedModel, []>;

def R88AsmParser : AsmParser {
  // Registers are matched as tokens: each register form is its own opcode.
  let ShouldEmitMatchRegisterName = 0;
}

def R88AsmParserVariant : AsmParserVariant {
  let RegisterPrefix = "";
}

def R88AsmWriter : AsmWriter {
  string AsmWriterClassName = "InstPrinter";
}

def R88 : Target {
  let InstructionSet = R88InstrInfo;
  let AssemblyParsers = [R88AsmParser];
  let AssemblyParserVariants = [R88AsmParserVariant];
  let AssemblyWriters = [R88AsmWriter];
  let AllowRegisterRenaming = 0;
}
