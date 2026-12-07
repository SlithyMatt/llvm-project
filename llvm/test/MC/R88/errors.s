; RUN: not llvm-mc -triple r88 %s -o /dev/null 2>&1 | FileCheck %s
; RUN: not llvm-mc -triple r88 -filetype=obj --defsym FAR=1 %s -o /dev/null 2>&1 \
; RUN:   | FileCheck %s --check-prefix=OBJ

.ifndef FAR
; CHECK: [[#@LINE+1]]:6: error: value doesn't fit in a byte
	lda #256
; CHECK: [[#@LINE+1]]:6: error: value doesn't fit in a byte
	lda #-129
; CHECK: [[#@LINE+1]]:6: error: value doesn't fit in 16 bits
	lda $10000
; CHECK: [[#@LINE+1]]:2: error: unknown instruction
	frob
; CHECK: [[#@LINE+1]]:6: error: 'inc' can't take that operand
	inc #1
; CHECK: [[#@LINE+1]]:8: error: unexpected token after the operand
	lda #1, b
; CHECK: [[#@LINE+1]]:7: error: only lo(page(x)) and hi(page(x)) can nest
	lda #lo(hi(x))
.else
; OBJ: [[#@LINE+1]]:{{[0-9]+}}: error: {{.*}}out of range
	jmpr far
	.fill 200, 1, 0
far:
.endif
