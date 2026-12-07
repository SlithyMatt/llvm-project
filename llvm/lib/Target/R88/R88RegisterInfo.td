//===-- R88RegisterInfo.td - Rocket88 registers ------------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The DWARF numbers are r88-backends' docs/ABI.md section 6. The
// pseudo-registers __r0-__r15 (DWARF 16-31) join these with code generation.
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

def GR8 : RegisterClass<"R88", [i8], 8, (add A, B, C)>;
def GR16 : RegisterClass<"R88", [i16], 8, (add BC, DD, EE)>;
def SPR : RegisterClass<"R88", [i16], 8, (add SP, PC)> {
  let isAllocatable = 0;
}
def FLAGS : RegisterClass<"R88", [i8], 8, (add P)> {
  let isAllocatable = 0;
}
