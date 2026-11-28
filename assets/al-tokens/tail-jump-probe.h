// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT

#define TAIL_STRING_(value) #value
#define TAIL_STRING(value) TAIL_STRING_(value)

#if TAIL_LEAS
#define TAIL_JUMP_PROBE(opcode) \
	__asm__ __volatile__("movl %k[seed], %%r10d\n\t" \
		".rept (" TAIL_STRING(TAIL_LEAS) " - " TAIL_STRING(TAIL_DEPTH) ")\n\t" \
		"leal 1(%%r10), %%r11d\n\t" \
		".endr\n\t" \
		".rept " TAIL_STRING(TAIL_DEPTH) "\n\t" \
		"leal 1(%%r11), %%r11d\n\t" \
		".endr" : : [seed] "r"((uint32_t)(opcode)) : "r10", "r11", "cc")
#else
#define TAIL_JUMP_PROBE(opcode) ((void)0)
#endif
