//===-- R88CallingConv.td - Rocket88 calling convention ----*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Arguments and results are assigned in R88CallLowering (docs/ABI.md
// section 3). The callee saves __r8-__r15 and SP.
//
//===----------------------------------------------------------------------===//

def CSR_R88 : CalleeSavedRegs<(add (sequence "R%u", 8, 15), SP)>;
// Interrupt handlers called straight from a vector save the pseudo-registers
// they use (the CPU saves A, B, C and P). TODO: DD and EE.
def CSR_R88_Interrupt : CalleeSavedRegs<(add (sequence "R%u", 0, 15), SP)>;
