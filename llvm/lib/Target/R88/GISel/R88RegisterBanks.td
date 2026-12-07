//===-- R88RegisterBanks.td - Rocket88 register banks ------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

// One bank: every value is in the pseudo-registers, or passing through the
// real registers at a call or return
def AnyRegBank : RegisterBank<"Any", [AnyR16, AnyR8]>;
