//===-- R88RegisterInfo.td - Rocket88 registers ------------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The DWARF numbers are r88-backends' docs/ABI.md section 6.
//
// Code generation keeps values in the pseudo-registers __r0-__r15: 32 bytes
// of memory (docs/ABI.md section 2) that the register allocator treats as
// registers. A, B, C, BC, DD and EE are not allocated: they carry arguments
// and results, and the pseudo-instructions use A and BC as scratch, saving
// them when they hold something (R88AsmPrinter).
//
//===----------------------------------------------------------------------===//

class R88Reg<string n, int dwarf> : Register<n> {
  let Namespace = "R88";
  let DwarfNumbers = [dwarf];
}

let Namespace = "R88" in {
def sub_lo : SubRegIndex<8>;
def sub_hi : SubRegIndex<8, 8>;
}

def A  : R88Reg<"a", 0>;
def B  : R88Reg<"b", 1>;
def C  : R88Reg<"c", 2>;
let SubRegIndices = [sub_hi, sub_lo], CoveredBySubRegs = 1 in
def BC : RegisterWithSubRegs<"bc", [B, C]> {
  let Namespace = "R88";
  let DwarfNumbers = [-1];  // Described as C, then B (DW_OP_piece)
}
def DD : R88Reg<"dd", 3>;
def EE : R88Reg<"ee", 4>;
def SP : R88Reg<"sp", 5>;
def P  : R88Reg<"p", 6>;   // The flags
def PC : R88Reg<"pc", 7>;  // The return address column

// The pseudo-registers: R<n> is __r<n>, R<n>L and R<n>H its bytes
foreach I = 0-15 in {
  def R#I#L : R88Reg<"__r"#I#"l", -1>;
  def R#I#H : R88Reg<"__r"#I#"h", -1>;
  let SubRegIndices = [sub_lo, sub_hi], CoveredBySubRegs = 1 in
  def R#I : RegisterWithSubRegs<"__r"#I, [!cast<Register>("R"#I#"L"),
                                          !cast<Register>("R"#I#"H")]> {
    let Namespace = "R88";
    let DwarfNumbers = [!add(16, I)];
  }
}

// The caller-saved pseudo-registers first, so leaf functions save none
def Imag8 : RegisterClass<"R88", [i8], 8,
    (add (interleave (sequence "R%uL", 0, 15), (sequence "R%uH", 0, 15)))>;
def Imag16 : RegisterClass<"R88", [i16], 8, (add (sequence "R%u", 0, 15))>;

// A, B, C, BC, DD and EE only carry arguments and results: no value is
// given a class with them in it, so the register allocator never picks
// them. They are allocatable all the same, because LLVM takes a register
// that is neither allocatable nor written in a function for a constant,
// and moves reads of it (an argument's copy) anywhere.
def GR8 : RegisterClass<"R88", [i8], 8, (add A, B, C)>;
def GR16 : RegisterClass<"R88", [i16], 8, (add BC, DD, EE)>;
// Anything a copy can read or write
def AnyR8 : RegisterClass<"R88", [i8], 8, (add Imag8, GR8)> {
  let isAllocatable = 0;
}
def AnyR16 : RegisterClass<"R88", [i16], 8, (add Imag16, GR16)> {
  let isAllocatable = 0;
}
def SPR : RegisterClass<"R88", [i16], 8, (add SP, PC)> {
  let isAllocatable = 0;
}
def FLAGS : RegisterClass<"R88", [i8], 8, (add P)> {
  let isAllocatable = 0;
}
