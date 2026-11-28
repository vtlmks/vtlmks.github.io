// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT

	.intel_syntax noprefix
	.text
	.globl _start

_start:
	mov eax, 203
	xor edi, edi
	mov esi, .Laffinity_end - .Laffinity
	lea rdx, [rip + .Laffinity]
	syscall
	test eax, eax
	jne .Laffinity_fail
	mov r13d, iterations
	.if chains
	.irp reg, r8, r9, r10, r11, r12, r14, r15, rbx
	mov \reg, 7
	.endr
	.p2align 6
.Lloop:
	.rept 128 / chains
	imul r8, r8, 3
	.if chains >= 2
	imul r9, r9, 3
	.endif
	.if chains >= 4
	imul r10, r10, 3
	imul r11, r11, 3
	.endif
	.if chains == 8
	imul r12, r12, 3
	imul r14, r14, 3
	imul r15, r15, 3
	imul rbx, rbx, 3
	.endif
	.endr
	.else
	mov r9d, 7
	.p2align 6
.Lloop:
	clflush [rip + .Lgate]
	clflush [rip + .Lprobe]
	mfence
	mov r8, [rip + .Lgate]
	.rept 128 - depth
	lea r10d, [r9 + 1]
	.endr
	.rept depth
	.if waiting
	lea r10d, [r8 + 1]
	.else
	lea r10d, [r9 + 1]
	.endif
	.endr
	mov r11, [rip + .Lprobe]
	xor eax, eax
	cpuid
	.endif
	sub r13d, 1
	jnz .Lloop

	.if chains
	movabs rax, expected
	cmp r8, rax
	jne .Lfail
	.if chains >= 2
	cmp r9, rax
	jne .Lfail
	.endif
	.if chains >= 4
	.irp reg, r10, r11
	cmp \reg, rax
	jne .Lfail
	.endr
	.endif
	.if chains == 8
	.irp reg, r12, r14, r15, rbx
	cmp \reg, rax
	jne .Lfail
	.endr
	.endif
	.else
	cmp r8, 7
	jne .Lfail
	cmp r11, 11
	jne .Lfail
	cmp r10d, 8
	jne .Lfail
	.endif
	xor edi, edi
	jmp .Lexit
.Laffinity_fail:
	mov edi, 2
	jmp .Lexit
.Lfail:
	mov edi, 1
.Lexit:
	mov eax, 60
	syscall

	.section .rodata
.Laffinity:
	.if cpu >= 8
	.zero cpu / 8
	.endif
	.byte 1 << (cpu % 8)
.Laffinity_end:
	.if !chains
	.p2align 12
.Lgate:
	.quad 7
	.p2align 12
.Lprobe:
	.quad 11
	.endif
	.section .note.GNU-stack,"",@progbits
