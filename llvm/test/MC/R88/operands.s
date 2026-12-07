; Each kind of operand, in the instruction syntax of gas and r88asm.
; RUN: llvm-mc -triple r88 -show-encoding %s | FileCheck %s

; Registers, register pairs, (bc) and (dd); any case
	nop
	lda b
	LDA C
	inc bc
	dec ee
	lda (bc)
	sta (dd)
	jmp (bc)
; CHECK:      nop                                     ; encoding: [0x00]
; CHECK-NEXT: lda	b                               ; encoding: [0x12]
; CHECK-NEXT: lda	c                               ; encoding: [0x13]
; CHECK-NEXT: inc	bc                              ; encoding: [0xfd]
; CHECK-NEXT: dec	ee                              ; encoding: [0x78]
; CHECK-NEXT: lda	(bc)                            ; encoding: [0x16]
; CHECK-NEXT: sta	(dd)                            ; encoding: [0x58]
; CHECK-NEXT: jmp	(bc)                            ; encoding: [0x46]

; #imm8, in each base: $ is hex and % binary
	lda #$12
	ldb #%10000001
	ldc #255
	cpa #'Z'
	add #-1
; CHECK:      lda	#$12                            ; encoding: [0x14,0x12]
; CHECK-NEXT: ldb	#$81                            ; encoding: [0x24,0x81]
; CHECK-NEXT: ldc	#$FF                            ; encoding: [0x34,0xff]
; CHECK-NEXT: cpa	#$5A                            ; encoding: [0x1c,0x5a]
; CHECK-NEXT: add	#$FF                            ; encoding: [0x84,0xff]

; abs16, and jumps and calls to it
	lda $1234
	sta 0xFFFF
	jsr there
	jmpz there+1
; CHECK:      lda	$1234                           ; encoding: [0x15,0x34,0x12]
; CHECK-NEXT: sta	$FFFF                           ; encoding: [0x1d,0xff,0xff]
; CHECK-NEXT: jsr	there                           ; encoding: [0x4d,A,A]
; CHECK-NEXT:   fixup A - offset: 1, value: there, kind: fixup_r88_call16
; CHECK-NEXT: jmpz	there+1                         ; encoding: [0x55,A,A]
; CHECK-NEXT:   fixup A - offset: 1, value: there+1, kind: fixup_r88_call16

; rel8: the fixup's value is relative to the offset byte
there:
	jmpr there
; CHECK:      jmpr	there                           ; encoding: [0x44,A]
; CHECK-NEXT:   fixup A - offset: 1, value: there-1, kind: fixup_r88_pcrel8

; lo(), hi(), page(), and sym & $FF and sym >> 8, which mean lo() and hi()
	lda #lo(sym)
	ldb #hi(sym+1)
	ldc #sym & $FF
	lda #sym >> 8
	.2byte page(sym)
	.byte lo(page(sym)), hi(page(sym))
; CHECK:      lda	#lo(sym)                        ; encoding: [0x10]
; CHECK-NEXT:   fixup A - offset: 1, value: lo(sym), kind: fixup_r88_zero
; CHECK-NEXT: ldb	#hi(sym+1)                      ; encoding: [0x20]
; CHECK-NEXT:   fixup A - offset: 1, value: hi(sym+1), kind: fixup_r88_zero
; CHECK-NEXT: ldc	#lo(sym)                        ; encoding: [0x30]
; CHECK-NEXT:   fixup A - offset: 1, value: lo(sym), kind: fixup_r88_zero
; CHECK-NEXT: lda	#hi(sym)                        ; encoding: [0x10]
; CHECK-NEXT:   fixup A - offset: 1, value: hi(sym), kind: fixup_r88_zero
; CHECK-NEXT: .2byte	page(sym)
; CHECK-NEXT: .byte	lo(page(sym))
; CHECK-NEXT: .byte	hi(page(sym))
