//===-- R88Pseudos.td - Rocket88 code generation pseudos ---*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// What instruction selection makes: operations on the pseudo-registers
// (Imag8, Imag16), which R88AsmPrinter expands into real instructions.
// They use A and BC as scratch, and save them first when they hold an
// argument or a result. Each one leaves the flags undefined, so no value
// lives in the flags from one instruction to the next: a comparison and the
// branch on it are one pseudo.
//
//===----------------------------------------------------------------------===//

// Any operand: a number, or a symbol (global, external symbol, block
// address, label), with R88II::MO_LO or MO_HI for one byte of it
def anyop : Operand<i16>;
def condcode : Operand<i8>;
def brtarget : Operand<OtherVT>;

class R88Pseudo<dag outs, dag ins> : R88Inst<outs, ins, ""> {
  let isPseudo = 1;
  let isCodeGenOnly = 1;
  let hasSideEffects = 0;
  let Defs = [P];
  let Size = 0;
}

// No def of P, though the expansion leaves the flags undefined like any
// pseudo's: P is reserved and nothing reads it between pseudos, and
// TargetInstrInfo won't rematerialize an instruction that defines a
// physical register. Without this, constants were spilled to the frame
// and reloaded rather than built again where they are used.
let isReMaterializable = 1, isAsCheapAsAMove = 1, Defs = []<Register> in {
def LDI8 : R88Pseudo<(outs Imag8:$d), (ins anyop:$v)>;
def LDI16 : R88Pseudo<(outs Imag16:$d), (ins anyop:$v)>;
}

// Copies between any two places, made by copyPhysReg
def MOV8 : R88Pseudo<(outs AnyR8:$d), (ins AnyR8:$s)>;
def MOV16 : R88Pseudo<(outs AnyR16:$d), (ins AnyR16:$s)>;

// Arithmetic and logic: d = a op b, and d = a op constant
multiclass ALU {
  def "8" : R88Pseudo<(outs Imag8:$d), (ins Imag8:$a, Imag8:$b)>;
  def "8i" : R88Pseudo<(outs Imag8:$d), (ins Imag8:$a, anyop:$b)>;
  def "16" : R88Pseudo<(outs Imag16:$d), (ins Imag16:$a, Imag16:$b)>;
  def "16i" : R88Pseudo<(outs Imag16:$d), (ins Imag16:$a, anyop:$b)>;
}
let isCommutable = 1 in {
defm ADD : ALU;
defm AND : ALU;
defm OR : ALU;
defm XOR : ALU;
}
defm SUB : ALU;

// The 16-bit pieces of wider additions and subtractions: co is the carry
// (or borrow) out as 0 or 1, ci the carry in
def UADDO16 : R88Pseudo<(outs Imag16:$d, Imag8:$co), (ins Imag16:$a, Imag16:$b)>;
def UADDE16 : R88Pseudo<(outs Imag16:$d, Imag8:$co),
                        (ins Imag16:$a, Imag16:$b, Imag8:$ci)>;
def USUBO16 : R88Pseudo<(outs Imag16:$d, Imag8:$co), (ins Imag16:$a, Imag16:$b)>;
def USUBE16 : R88Pseudo<(outs Imag16:$d, Imag8:$co),
                        (ins Imag16:$a, Imag16:$b, Imag8:$ci)>;

// Shifts by a constant, or by a variable amount (a loop)
multiclass SHIFT {
  def "8i" : R88Pseudo<(outs Imag8:$d), (ins Imag8:$a, anyop:$n)>;
  def "8" : R88Pseudo<(outs Imag8:$d), (ins Imag8:$a, Imag8:$n)>;
  def "16i" : R88Pseudo<(outs Imag16:$d), (ins Imag16:$a, anyop:$n)>;
  def "16" : R88Pseudo<(outs Imag16:$d), (ins Imag16:$a, Imag8:$n)>;
}
defm SHL : SHIFT;
defm LSHR : SHIFT;
defm ASHR : SHIFT;

// Extensions of a byte to 16 bits
def ZEXT16 : R88Pseudo<(outs Imag16:$d), (ins Imag8:$s)>;
def SEXT16 : R88Pseudo<(outs Imag16:$d), (ins Imag8:$s)>;

// d = cc(a, b) ? 1 : 0, with cc a CmpInst::Predicate
def SETCC8 : R88Pseudo<(outs Imag8:$d), (ins Imag8:$a, anyop:$b, condcode:$cc)>;
def SETCC16 : R88Pseudo<(outs Imag8:$d), (ins Imag16:$a, anyop:$b, condcode:$cc)>;

// d = c ? t : f
def SELECT8 : R88Pseudo<(outs Imag8:$d), (ins Imag8:$c, Imag8:$t, Imag8:$f)>;
def SELECT16 : R88Pseudo<(outs Imag16:$d), (ins Imag8:$c, Imag16:$t, Imag16:$f)>;

// Memory: through a pointer plus a constant offset; at an absolute address
// (a symbol plus an offset, or a number); and in the stack frame (a frame
// index plus an offset, which becomes an offset from SP)
let mayLoad = 1 in {
def LD8 : R88Pseudo<(outs Imag8:$d), (ins Imag16:$p, anyop:$off)>;
def LD16 : R88Pseudo<(outs Imag16:$d), (ins Imag16:$p, anyop:$off)>;
def LD8A : R88Pseudo<(outs Imag8:$d), (ins anyop:$addr)>;
def LD16A : R88Pseudo<(outs Imag16:$d), (ins anyop:$addr)>;
def LD8F : R88Pseudo<(outs Imag8:$d), (ins anyop:$fi, anyop:$off)>;
def LD16F : R88Pseudo<(outs Imag16:$d), (ins anyop:$fi, anyop:$off)>;
def LD8FS : R88Pseudo<(outs Imag8:$d), (ins anyop:$base, anyop:$off)>;
def LD16FS : R88Pseudo<(outs Imag16:$d), (ins anyop:$base, anyop:$off)>;
}
let mayStore = 1 in {
def ST8 : R88Pseudo<(outs), (ins Imag8:$v, Imag16:$p, anyop:$off)>;
def ST16 : R88Pseudo<(outs), (ins Imag16:$v, Imag16:$p, anyop:$off)>;
def ST8A : R88Pseudo<(outs), (ins Imag8:$v, anyop:$addr)>;
def ST16A : R88Pseudo<(outs), (ins Imag16:$v, anyop:$addr)>;
def ST8F : R88Pseudo<(outs), (ins Imag8:$v, anyop:$fi, anyop:$off)>;
def ST16F : R88Pseudo<(outs), (ins Imag16:$v, anyop:$fi, anyop:$off)>;
def ST8FS : R88Pseudo<(outs), (ins Imag8:$v, anyop:$base, anyop:$off)>;
def ST16FS : R88Pseudo<(outs), (ins Imag16:$v, anyop:$base, anyop:$off)>;
}
// The address of a stack object
def FRAMEADDR : R88Pseudo<(outs Imag16:$d), (ins anyop:$fi, anyop:$off)>;
def FRAMEADDRS : R88Pseudo<(outs Imag16:$d), (ins anyop:$base, anyop:$off)>;

// SP += n, in prologues and epilogues
def ADJSP : R88Pseudo<(outs), (ins anyop:$n)>;

// Branches. BRCC8 and BRCC16 branch when cc(a, b) holds; BRNZ and BRZ test
// a byte.
let isTerminator = 1, isBranch = 1 in {
let isBarrier = 1 in
def BR : R88Pseudo<(outs), (ins brtarget:$t)>;
def BRCC8 : R88Pseudo<(outs), (ins Imag8:$a, anyop:$b, condcode:$cc, brtarget:$t)>;
def BRCC16 : R88Pseudo<(outs), (ins Imag16:$a, anyop:$b, condcode:$cc, brtarget:$t)>;
def BRNZ : R88Pseudo<(outs), (ins Imag8:$c, brtarget:$t)>;
def BRZ : R88Pseudo<(outs), (ins Imag8:$c, brtarget:$t)>;
}
// A computed goto
let isTerminator = 1, isBranch = 1, isIndirectBranch = 1, isBarrier = 1 in
def BRIND : R88Pseudo<(outs), (ins Imag16:$t)>;

// Calls: to a symbol (JSR), and through a pointer, which is called by
// pushing the return address and the pointer and doing RTS; ICALL's
// call frame has 4 bytes for them below the stack arguments
let isCall = 1 in {
def CALL : R88Pseudo<(outs), (ins anyop:$callee)>;
def ICALL : R88Pseudo<(outs), (ins Imag16:$callee)>;
}

let isReturn = 1, isTerminator = 1, isBarrier = 1 in
def RET : R88Pseudo<(outs), (ins)>;

// Dynamic stack allocation (alloca, variable-length arrays): SP -= size,
// and d is the new space, which is above the outgoing arguments' area at
// SP. Saving and restoring SP; and in a function with these, the frame
// pointer, __r15, which is set to SP after the prologue's register saves
// (SETFP) and put back in SP before the epilogue's restores (RESTORESP).
let Defs = [SP, P], Uses = [SP], hasSideEffects = 1 in {
def DYNALLOC : R88Pseudo<(outs Imag16:$d), (ins Imag16:$size)>;
def STACKRESTORE : R88Pseudo<(outs), (ins Imag16:$s)>;
def RESTORESP : R88Pseudo<(outs), (ins)>;
}
let Uses = [SP], hasSideEffects = 1 in {
def STACKSAVE : R88Pseudo<(outs Imag16:$d), (ins)>;
def SETFP : R88Pseudo<(outs), (ins)>;
}

// The call frame is reserved in the stack frame, so these only mark calls
let Defs = [SP], Uses = [SP] in {
def ADJCALLSTACKDOWN : R88Pseudo<(outs), (ins anyop:$amt1, anyop:$amt2)>;
def ADJCALLSTACKUP : R88Pseudo<(outs), (ins anyop:$amt1, anyop:$amt2)>;
}
