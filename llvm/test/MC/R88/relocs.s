; Every ELF v0 relocation (docs/ELF.md in r88-backends), and when one is
; made at all.
; RUN: llvm-mc -triple r88 -filetype=obj %s -o %t.o
; RUN: llvm-readobj -h -r %t.o | FileCheck %s

	.text
	.globl fn
	.type fn, @function
fn:
	.byte ext
	.2byte ext+1
	lda ext
	jsr ext
	jmpz ext+2
	lda #lo(ext+2)
	lda #hi(ext)
	.byte lo(ext), hi(ext)
	jmpr ext
	.4byte ext
	.2byte page(ext)
	lda #lo(page(ext))
	lda #hi(page(ext))
	; sym & $FF and sym >> 8 are lo(sym) and hi(sym)
	ldb #ext & $FF
	ldc #ext >> 8
	; A function's relocations name it; a local label's, its section
	jsr fn
	jmp local
	; A relative branch to a global symbol in its own section needs none,
	; as with gas; to a weak one it does
	jmpr fn
	jmpr weakfn
local:
	.weak weakfn
weakfn:
	rts

; CHECK:      Machine: EM_R88 (0x5288)
; CHECK:      Flags [ (0x0)
; CHECK:      Section ({{.*}}) .rela.text {
; CHECK-NEXT:   0x0 R_R88_8 ext 0x0
; CHECK-NEXT:   0x1 R_R88_16 ext 0x1
; CHECK-NEXT:   0x4 R_R88_16 ext 0x0
; CHECK-NEXT:   0x7 R_R88_CALL16 ext 0x0
; CHECK-NEXT:   0xA R_R88_CALL16 ext 0x2
; CHECK-NEXT:   0xD R_R88_LO8 ext 0x2
; CHECK-NEXT:   0xF R_R88_HI8 ext 0x0
; CHECK-NEXT:   0x10 R_R88_LO8 ext 0x0
; CHECK-NEXT:   0x11 R_R88_HI8 ext 0x0
; CHECK-NEXT:   0x13 R_R88_PCREL8 ext 0xFFFFFFFF
; CHECK-NEXT:   0x14 R_R88_32 ext 0x0
; CHECK-NEXT:   0x18 R_R88_PAGE16 ext 0x0
; CHECK-NEXT:   0x1B R_R88_PAGE_LO8 ext 0x0
; CHECK-NEXT:   0x1D R_R88_PAGE_HI8 ext 0x0
; CHECK-NEXT:   0x1F R_R88_LO8 ext 0x0
; CHECK-NEXT:   0x21 R_R88_HI8 ext 0x0
; CHECK-NEXT:   0x23 R_R88_CALL16 fn 0x0
; CHECK-NEXT:   0x26 R_R88_CALL16 .text 0x2C
; CHECK-NEXT:   0x2B R_R88_PCREL8 weakfn 0xFFFFFFFF
; CHECK-NEXT: }
