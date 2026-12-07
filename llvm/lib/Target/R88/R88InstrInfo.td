//===-- R88InstrInfo.td - Rocket88 instructions ------------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The classes and operands of R88InstrTable.td, which r88-backends'
// isa/gen_llvm.py generates from isa/opcodes.tsv. Every instruction is an
// opcode byte, then nothing, an 8-bit immediate or offset, or a 16-bit
// address (low byte first). Each register form is its own opcode, so
// registers appear in the syntax as literal tokens.
//
//===----------------------------------------------------------------------===//

// #imm8: a number or an expression, written with #
def Imm8AsmOperand : AsmOperandClass {
  let Name = "Imm8";
  let RenderMethod = "addExprOperands";
}
def imm8 : Operand<i8> {
  let ParserMatchClass = Imm8AsmOperand;
  let EncoderMethod = "getImm8OpValue";
  let PrintMethod = "printImm8";
  let OperandType = "OPERAND_IMMEDIATE";
}

// abs16: an address
def Addr16AsmOperand : AsmOperandClass {
  let Name = "Addr16";
  let RenderMethod = "addExprOperands";
}
def addr16 : Operand<i16> {
  let ParserMatchClass = Addr16AsmOperand;
  let EncoderMethod = "getAddr16OpValue";
  let PrintMethod = "printAddr16";
  let OperandType = "OPERAND_MEMORY";
}
// The address of a JMP or JSR (and their conditional forms): R_R88_CALL16
def call16 : Operand<i16> {
  let ParserMatchClass = Addr16AsmOperand;
  let EncoderMethod = "getCall16OpValue";
  let PrintMethod = "printAddr16";
  let OperandType = "OPERAND_PCREL";
}

// rel8: a branch target, relative to the next instruction
def BrTarget8AsmOperand : AsmOperandClass {
  let Name = "BrTarget8";
  let RenderMethod = "addExprOperands";
}
def brtarget8 : Operand<OtherVT> {
  let ParserMatchClass = BrTarget8AsmOperand;
  let EncoderMethod = "getBrTarget8OpValue";
  let DecoderMethod = "decodeBrTarget8";
  let PrintMethod = "printBrTarget8";
  let OperandType = "OPERAND_PCREL";
}

class R88Inst<dag outs, dag ins, string asmstr> : Instruction {
  let Namespace = "R88";
  let OutOperandList = outs;
  let InOperandList = ins;
  let AsmString = asmstr;
  let DecoderNamespace = "R88";
  let hasSideEffects = 1;
}

// An opcode alone
class R88I1<bits<8> op, string asmstr> : R88Inst<(outs), (ins), asmstr> {
  field bits<8> Inst;
  field bits<8> SoftFail = 0;
  let Inst = op;
  let Size = 1;
}

// An opcode and a byte
class R88I2<bits<8> op, dag ins, string asmstr> : R88Inst<(outs), ins, asmstr> {
  field bits<16> Inst;
  field bits<16> SoftFail = 0;
  bits<8> v;
  let Inst{7-0} = op;
  let Inst{15-8} = v;
  let Size = 2;
}

// An opcode and a 16-bit address
class R88I3<bits<8> op, dag ins, string asmstr> : R88Inst<(outs), ins, asmstr> {
  field bits<24> Inst;
  field bits<24> SoftFail = 0;
  bits<16> v;
  let Inst{7-0} = op;
  let Inst{23-8} = v;
  let Size = 3;
}

// The undocumented NOPs, decoded by hand: the operand is the bytes
def nopbytes : Operand<i32> {
  let PrintMethod = "printNopBytes";
}
class R88NopAlt<int size> : R88Inst<(outs), (ins nopbytes:$bytes), "$bytes"> {
  let isPseudo = 1;
  let isCodeGenOnly = 1;
  let Size = size;
}

// A #imm8 instruction whose operand isn't known yet, emitted as its Zero
// form: relaxation turns it into the #imm8 form unless the operand comes
// out 0 (R88AsmBackend).
class R88ZeroRelax : R88Inst<(outs), (ins imm8:$v), ""> {
  let isPseudo = 1;
  let isCodeGenOnly = 1;
  let Size = 1;
}

include "R88InstrTable.td"

include "R88Pseudos.td"
