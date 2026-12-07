; An #imm8 instruction whose operand is 0 takes its one-byte Zero form, as
; gas chooses it: for #0, and for a symbol that comes out 0 only later.
; One that is a relocation, or not 0, keeps the #imm8 form.
; RUN: llvm-mc -triple r88 -filetype=obj %s -o %t.o
; RUN: llvm-objdump -d -r %t.o | FileCheck %s

	lda #0
	ldb #ZERO
	ldc #ONE
	add #ZERO+ONE-1
	cpa #lo(sym)
	sub #hi(here)
	and #lo(page(ZERO))
here:
	nop

; CHECK:      0: 10           	ldaz
; CHECK-NEXT: 1: 20           	ldbz
; CHECK-NEXT: 2: 34 01        	ldc	#$01
; CHECK-NEXT: 4: 80           	addz
; CHECK-NEXT: 5: 1c 00        	cpa	#$00
; CHECK-NEXT:   00000006:  R_R88_LO8	sym
; CHECK-NEXT: 7: 94 00        	sub	#$00
; CHECK-NEXT:   00000008:  R_R88_HI8	.text+0xb
; CHECK-NEXT: 9: d4 00        	and	#$00
; CHECK-NEXT:   0000000a:  R_R88_PAGE_LO8	*ABS*

ZERO = 0
ONE = 1
