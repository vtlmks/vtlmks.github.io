# Copyright (c) 2026 Peter Fors
# SPDX-License-Identifier: MIT

.intel_syntax noprefix
.text
.balign 4096
.Lpages:
.org .Lpages + 0xd60, 0x90
.Lwide:
	add rsi, 32
	# Bit 12 is clear in the probe. Both five-byte instructions produce zero.
#ifdef REGISTER
	vmovd eax, xmm2
#else
	vmovd eax, xmm0
#endif
#ifdef CONSTANT
	mov eax, 0
#else
	and eax, 0x1000
#endif
	or eax, 12
	imul eax, eax, 1
	imul eax, eax, 1
	imul eax, eax, 1
	.rept 4
	vmovdqu [rdx], xmm0
	add rdx, rax
	.endr
	cmp rsi, r9
	je .Ldone
	jmp .Lload
# The paired layouts exchange a four-byte load and a four-byte NOP across the page boundary.
.org .Lpages + 0xffc, 0x90
.Lload:
#ifdef SECOND
	.byte 0x0f,0x1f,0x40,0x00
#endif
	vmovdqu ymm0, [rsi]
#ifdef FIRST
	.byte 0x0f,0x1f,0x40,0x00
#endif
	vptest ymm0, ymm2
	jne .Lwide
	add rsi, 32
	mov rax, r9
#ifndef STEP
#define STEP 16
#endif
	add rdx, STEP
	sub rax, rsi
#if defined(WIDTH) && WIDTH == 0
	.byte 0x0f,0x1f,0x44,0x00,0x00
#elif WIDTH == 32
	vmovdqu [rdx-STEP], ymm0
#else
	vmovdqu [rdx-STEP], xmm0
#endif
	cmp rax, 0
	jg .Lload
.Ldone:
	vzeroupper
	mov rax, rdx
	sub rax, rdi
	ret
.org .Lpages + 0x1100, 0x90
.globl workload
.type workload, @function
workload:
	lea r9, [rdi+rsi*2]
	mov rsi, rdi
	mov rdi, rdx
	vpcmpeqd ymm2, ymm2, ymm2
	vpsllw ymm2, ymm2, 15
	jmp .Lload
.size workload, .-workload
.org .Lpages + 0x2000, 0x90
.section .note.GNU-stack,"",@progbits
