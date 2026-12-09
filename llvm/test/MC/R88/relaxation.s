; Widen relative unconditional jumps and calls when their targets do not fit.
; RUN: llvm-mc -triple r88 -filetype=obj %s -o %t.o
; RUN: llvm-objdump -d -r %t.o | FileCheck %s

	jmpr .Lnear
.Lnear:
	nop
	jsrr .Lnear_call
.Lnear_call:
	rts
	jmpr .Lfar
	.space 128
.Lfar:
	nop
	jsrr .Lfar_call
	.space 128
.Lfar_call:
	rts
	jmpr external
	jsrr external_function

; CHECK:      0: 44 00
; CHECK:      2: 00
; CHECK:      3: 4c 00
; CHECK:      6: 45 00 00
; CHECK-NEXT: 00000007:  R_R88_CALL16	.text+0x89
; CHECK:     89: 00
; CHECK:     8a: 4d 00 00
; CHECK-NEXT: 0000008b:  R_R88_CALL16	.text+0x10d
; CHECK:    10d: f2
; CHECK:    10e: 45 00 00
; CHECK-NEXT: 0000010f:  R_R88_CALL16	external
; CHECK:    111: 4d 00 00
; CHECK-NEXT: 00000112:  R_R88_CALL16	external_function
