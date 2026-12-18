// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT

#define _GNU_SOURCE
#define FFUTF_IMPLEMENTATION
#include "utf8_utf16le.h"
#include <linux/perf_event.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define SIZE 32768
#define BATCH (32u << 20)

enum operation {
	LOAD,
	ASCII,
	UTF8,
	CONTROL,
	LINES,
	BYTES,
	PUNCTUATION,
	REDUCE,
	LOAD2,
	LOAD8,
	PAIRED,
	OPERATIONS,
	LOAD5 = OPERATIONS
};

struct counters {
	uint64_t count;
	uint64_t enabled;
	uint64_t running;
	uint64_t value[4];
};

__attribute__((aligned(4096)))
static uint8_t arena[49152];
static uint8_t punctuation[64];

// [=]===^=[ load ]=============================================================================[=]
__attribute__((target("avx512vbmi"), noinline))
static uint64_t load(uint8_t *input, size_t len) {
	for(size_t i = 0; i < len; i += 256) {
		size_t pos = i;
#ifdef FIXED
		pos = 0;
		__asm__ volatile("" : "+m"(*(uint8_t (*)[256])input));
#endif
		__m512i a = _mm512_load_si512(input + pos);
		__m512i b = _mm512_load_si512(input + pos + 64);
		__m512i c = _mm512_load_si512(input + pos + 128);
		__m512i d = _mm512_load_si512(input + pos + 192);
		__asm__ volatile("" : : "v"(a), "v"(b), "v"(c), "v"(d));

	}

	return 1;

}

// [=]===^=[ load2 ]============================================================================[=]
__attribute__((target("avx512vbmi"), noinline))
static uint64_t load2(uint8_t *input, size_t len) {
	for(size_t i = 0; i < len; i += 128) {
		__m512i a = _mm512_load_si512(input + i);
		__m512i b = _mm512_load_si512(input + i + 64);
		__asm__ volatile("" : : "v"(a), "v"(b));

	}

	return 1;

}

// [=]===^=[ load5 ]============================================================================[=]
__attribute__((target("avx512vbmi"), noinline))
static uint64_t load5(uint8_t *input, size_t len) {
	for(size_t i = 0; i < len; i += 320) {
		size_t pos = i;
#ifdef FIXED
		pos = 0;
		__asm__ volatile("" : "+m"(*(uint8_t (*)[320])input));
#endif
		__m512i a = _mm512_load_si512(input + pos);
		__m512i b = _mm512_load_si512(input + pos + 64);
		__m512i c = _mm512_load_si512(input + pos + 128);
		__m512i d = _mm512_load_si512(input + pos + 192);
		__m512i e = _mm512_load_si512(input + pos + 256);
		__asm__ volatile("" : : "v"(a), "v"(b), "v"(c), "v"(d), "v"(e));

	}

	return 1;

}

// [=]===^=[ load8 ]============================================================================[=]
__attribute__((target("avx512vbmi"), noinline))
static uint64_t load8(uint8_t *input, size_t len) {
	for(size_t i = 0; i < len; i += 512) {
		__m512i a = _mm512_load_si512(input + i);
		__m512i b = _mm512_load_si512(input + i + 64);
		__m512i c = _mm512_load_si512(input + i + 128);
		__m512i d = _mm512_load_si512(input + i + 192);
		__m512i e = _mm512_load_si512(input + i + 256);
		__m512i f = _mm512_load_si512(input + i + 320);
		__m512i g = _mm512_load_si512(input + i + 384);
		__m512i h = _mm512_load_si512(input + i + 448);
		__asm__ volatile("" : : "v"(a), "v"(b), "v"(c), "v"(d), "v"(e), "v"(f), "v"(g), "v"(h));

	}

	return 1;

}

// [=]===^=[ reduce ]===========================================================================[=]
__attribute__((target("avx512vbmi"), noinline))
static uint64_t reduce(uint8_t *input, size_t len) {
	__m512i high = _mm512_setzero_si512();

	for(size_t i = 0; i < len; i += 256) {
		__m512i a = _mm512_load_si512(input + i);
		__m512i b = _mm512_load_si512(input + i + 64);
		__m512i c = _mm512_load_si512(input + i + 128);
		__m512i d = _mm512_load_si512(input + i + 192);
		high = _mm512_ternarylogic_epi32(high, a, b, 0xfe);
		high = _mm512_ternarylogic_epi32(high, c, d, 0xfe);

	}

	return !_mm512_movepi8_mask(high);

}

// [=]===^=[ paired ]===========================================================================[=]
__attribute__((target("avx512vbmi"), noinline))
static uint64_t paired(uint8_t *input, size_t len) {
	__m512i high = _mm512_setzero_si512();
	__m512i other = _mm512_setzero_si512();

	for(size_t i = 0; i < len; i += 256) {
		__m512i a = _mm512_load_si512(input + i);
		__m512i b = _mm512_load_si512(input + i + 64);
		__m512i c = _mm512_load_si512(input + i + 128);
		__m512i d = _mm512_load_si512(input + i + 192);
		high = _mm512_ternarylogic_epi32(high, a, b, 0xfe);
		other = _mm512_ternarylogic_epi32(other, c, d, 0xfe);

	}

	return !_mm512_movepi8_mask(_mm512_or_si512(high, other));

}

// [=]===^=[ ascii ]============================================================================[=]
__attribute__((target("avx512vbmi"), noinline))
static uint64_t ascii(uint8_t *input, size_t len) {
	for(size_t i = 0; i < len; i += 256) {
		__m512i a = _mm512_load_si512(input + i);
		__m512i b = _mm512_load_si512(input + i + 64);
		__m512i c = _mm512_load_si512(input + i + 128);
		__m512i d = _mm512_load_si512(input + i + 192);

		if(_mm512_movepi8_mask(_mm512_or_si512(_mm512_ternarylogic_epi32(a, b, c, 0xfe), d))) {
			return 0;

		}
	}

	return 1;

}

// [=]===^=[ utf8 ]=============================================================================[=]
__attribute__((noinline))
static uint64_t utf8(uint8_t *input, size_t len) {
	return ffutf__validate_avx512(input, len);

}

// [=]===^=[ control ]==========================================================================[=]
__attribute__((target("avx512vbmi"), noinline))
static uint64_t control(uint8_t *input, size_t len) {
	__m512i low = _mm512_set1_epi8(127);

	for(size_t i = 0; i < len; i += 256) {
		__m512i a = _mm512_load_si512(input + i);
		__m512i b = _mm512_load_si512(input + i + 64);
		__m512i c = _mm512_load_si512(input + i + 128);
		__m512i d = _mm512_load_si512(input + i + 192);
		low = _mm512_min_epi8(low, _mm512_min_epi8(_mm512_min_epi8(a, b), _mm512_min_epi8(c, d)));

	}

	return _mm512_movepi8_mask(low) ? 0 : 1 + 2u * !!_mm512_cmp_epu8_mask(low, _mm512_set1_epi8(32), _MM_CMPINT_LT);

}

// [=]===^=[ count ]============================================================================[=]
__attribute__((target("avx512vbmi,popcnt"), always_inline))
static inline uint64_t count(uint8_t *input, size_t len, enum operation op) {
	__m512i table = _mm512_loadu_si512(punctuation);
	__m512i high = _mm512_setzero_si512();
	__m512i totals[4] = { 0 };
	uint64_t hits = 0;

	for(size_t i = 0; i < len; i += 256) {
		__m512i data[4];

		for(uint32_t j = 0; j < 4; ++j) {
			__m512i x = _mm512_load_si512(input + i + 64 * j);
			__m512i match = op == PUNCTUATION ? _mm512_permutexvar_epi8(x, table) : _mm512_set1_epi8('\n');
			__mmask64 mask = _mm512_cmpeq_epi8_mask(x, match);
			data[j] = x;

			if(op == BYTES) {
				totals[j] = _mm512_mask_sub_epi8(totals[j], mask, totals[j], _mm512_set1_epi8(-1));

			} else {
				hits += __builtin_popcountll(mask);

			}
		}

		high = _mm512_ternarylogic_epi32(high, data[0], data[1], 0xfe);
		high = _mm512_ternarylogic_epi32(high, data[2], data[3], 0xfe);

	}

	if(op == BYTES) {
		__m512i sums = _mm512_setzero_si512();

		for(uint32_t j = 0; j < 4; ++j) {
			sums = _mm512_add_epi64(sums, _mm512_sad_epu8(totals[j], _mm512_setzero_si512()));

		}

		hits = _mm512_reduce_add_epi64(sums);

	}

	return _mm512_movepi8_mask(high) ? 0 : 1 + 2 * hits;

}

// [=]===^=[ lines ]============================================================================[=]
__attribute__((target("avx512vbmi,popcnt"), noinline))
static uint64_t lines(uint8_t *input, size_t len) {
	return count(input, len, LINES);

}

// [=]===^=[ bytes ]============================================================================[=]
__attribute__((target("avx512vbmi,popcnt"), noinline))
static uint64_t bytes(uint8_t *input, size_t len) {
	return count(input, len, BYTES);

}

// [=]===^=[ structural ]=======================================================================[=]
__attribute__((target("avx512vbmi,popcnt"), noinline))
static uint64_t structural(uint8_t *input, size_t len) {
	return count(input, len, PUNCTUATION);

}

// [=]===^=[ timestamp ]========================================================================[=]
static uint64_t timestamp(void) {
	struct timespec t;

	if(clock_gettime(CLOCK_MONOTONIC_RAW, &t)) {
		perror("clock_gettime");
		exit(EXIT_FAILURE);

	}

	return t.tv_sec * 1000000000ull + t.tv_nsec;

}

// [=]===^=[ read_group ]=======================================================================[=]
static struct counters read_group(int32_t fd) {
	struct counters data;

	if(read(fd, &data, sizeof(data)) != sizeof(data) || data.count != 4) {
		fputs("PMU group read failed\n", stderr);
		exit(EXIT_FAILURE);

	}

	return data;

}

// [=]===^=[ bench ]============================================================================[=]
static void bench(int32_t fd, uint32_t round, enum operation op, size_t length, int32_t offset) {
	static uint64_t (*functions[])(uint8_t *, size_t) = { load, ascii, utf8, control, lines, bytes, structural, reduce, load2, load8, paired, load5 };
	static char *names[] = { "load", "ascii", "utf8", "control", "lines", "bytes", "structural", "reduce", "load2", "load8", "paired", "load5" };
	uint64_t (*fn)(uint8_t *, size_t) = functions[op];
	uint8_t *input = arena + 0x240;
	size_t calls = BATCH / length;
	uint64_t expected = 1;

	if(offset >= 0) {
		input[offset] = 0xc3;
		input[offset + 1] = 0xa9;

	}

	if(op == LINES || op == BYTES || op == PUNCTUATION) {
		for(size_t i = 0; i < length; ++i) {
			expected += 2 * (op == PUNCTUATION ? strchr("{}[]:,", input[i]) != NULL : input[i] == '\n');

		}
	} else if(op == CONTROL) {
		expected = 3;

	}

	uint64_t sum = 0;
	__asm__ volatile("" : "+r"(fn));

	for(size_t i = 0; i < 32; ++i) {
		sum += fn(input, length);

	}

	struct counters before = read_group(fd);
	uint64_t start = timestamp();

	for(size_t i = 0; i < calls; ++i) {
		__asm__ volatile("" : "+m"(*(uint8_t (*)[length])input));
		sum += fn(input, length);

	}

	uint64_t elapsed = timestamp() - start;
	struct counters after = read_group(fd);

	if(sum != expected * (calls + 32) || after.running == before.running || after.running - before.running != after.enabled - before.enabled) {
		fputs("Wrong result or PMU group multiplexed\n", stderr);
		exit(EXIT_FAILURE);

	}

	printf("%u,%s,%zu,%d,%zu,%ju,%ju,%ju,%ju,%ju\n", round, names[op], length, offset, calls, (uintmax_t)elapsed, (uintmax_t)(after.value[0] - before.value[0]), (uintmax_t)(after.value[1] - before.value[1]), (uintmax_t)(after.value[2] - before.value[2]), (uintmax_t)(after.value[3] - before.value[3]));

	if(offset >= 0) {
		input[offset] = 'a';
		input[offset + 1] = 'b';

	}
}

// [=]===^=[ main ]=============================================================================[=]
int main(void) {
	uint8_t *input = arena + 0x240;
	char line[] = "{\"id\":12345,\"name\":\"abcdefghij\",\"ok\":true,\"tags\":[\"one\",\"two\"]}\n";
	char symbols[] = "{}[]:,";
	uint32_t events[] = { PERF_COUNT_HW_CPU_CYCLES, PERF_COUNT_HW_INSTRUCTIONS, PERF_COUNT_HW_BRANCH_INSTRUCTIONS, PERF_COUNT_HW_BRANCH_MISSES };
	int32_t fds[4];
	cpu_set_t cpus;

	if(sched_getaffinity(0, sizeof(cpus), &cpus) || CPU_COUNT(&cpus) != 1 || sched_getscheduler(0) != SCHED_OTHER || !__builtin_cpu_supports("avx512vbmi") || !__builtin_cpu_supports("popcnt")) {
		fputs("Pin to one AVX-512 VBMI CPU with normal scheduling\n", stderr);
		return EXIT_FAILURE;

	}

	memset(punctuation, 0xff, sizeof(punctuation));

	for(size_t i = 0; i < sizeof(symbols) - 1; ++i) {
		punctuation[symbols[i] & 63] = symbols[i];

	}

	for(size_t i = 0; i < 45 * 1024; i += sizeof(line) - 1) {
		memcpy(input + i, line, sizeof(line) - 1);

	}

	if(sizeof(line) != 65 || input[20] != 'a' || input[21] != 'b' || !utf8(input, SIZE) || !ascii(input, SIZE)) {
		return EXIT_FAILURE;

	}

	input[SIZE - 1] = 0xc3;

	if(utf8(input, SIZE) || ascii(input, SIZE) || paired(input, SIZE) || reduce(input, SIZE) || control(input, SIZE) || lines(input, SIZE) || bytes(input, SIZE) || structural(input, SIZE)) {
		return EXIT_FAILURE;

	}

	input[SIZE - 1] = '\n';

	for(uint32_t i = 0; i < 4; ++i) {
		struct perf_event_attr attr = { .type = PERF_TYPE_HARDWARE, .size = sizeof(attr), .config = events[i], .read_format = PERF_FORMAT_GROUP | PERF_FORMAT_TOTAL_TIME_ENABLED | PERF_FORMAT_TOTAL_TIME_RUNNING, .exclude_kernel = 1, .exclude_hv = 1 };
		fds[i] = syscall(SYS_perf_event_open, &attr, 0, -1, i ? fds[0] : -1, PERF_FLAG_FD_CLOEXEC);

		if(fds[i] < 0) {
			perror("perf_event_open");
			return EXIT_FAILURE;

		}
	}

	uint64_t warm = 0;
	uint64_t (*fn)(uint8_t *, size_t) = utf8;
	__asm__ volatile("" : "+r"(fn));

	for(uint32_t i = 0; i < 262144; ++i) {
		warm += fn(input, SIZE);

	}

	if(warm != 262144) {
		return EXIT_FAILURE;

	}

#ifdef PLACEMENT
	printf("positions,");
#endif
	puts("round,scan,size,accent,calls,ns,cycles,instructions,branches,misses");

	for(uint32_t round = 0; round < 5; ++round) {
#ifdef PLACEMENT
		for(uint32_t j = 0; j < 34; ++j) {
			uint32_t layout = round & 1 ? 33 - j : j;
			uint32_t state = 0x9e3779b9u * (layout + 1);
			uint32_t positions[64];

			memset(input, 'x', SIZE);

			for(uint32_t i = 0; i < 64; ++i) {
				uint32_t pos = 20 + i * (layout ? 2 : 512);

				if(layout >= 2 && i) {
					do {
						state ^= state << 13;
						state ^= state >> 17;
						state ^= state << 5;
						pos = 22 + state % (SIZE - 23);

					} while(input[pos] != 'x' || input[pos + 1] != 'x');
				}

				positions[i] = pos;
				input[pos] = 0xc3;
				input[pos + 1] = 0xa9;

			}

			for(uint32_t i = 0; i < 64; ++i) {
				printf("%u%c", positions[i], i == 63 ? ',' : ' ');

			}

			bench(fds[0], round, UTF8, SIZE, -5 - (int32_t)layout);

		}
#elif defined(ASCII_SWEEP)
		for(uint32_t j = 0; j <= 64; ++j) {
			uint32_t n = round & 1 ? 160 - j : 96 + j;
			bench(fds[0], round, round & 2 ? PAIRED : ASCII, 256 * n, -4);
			bench(fds[0], round, round & 2 ? ASCII : PAIRED, 256 * n, -4);

		}
#elif defined(FIXED)
		for(uint32_t j = 0; j <= 48; ++j) {
			uint32_t n = round & 1 ? 144 - j : 96 + j;
			bench(fds[0], round, LOAD, 256 * n, -3);
			bench(fds[0], round, LOAD5, 320 * n, -3);

		}
#else
		for(uint32_t j = 0; j < 11; ++j) {
			size_t length = 1024 * (j ? j * 4 : 1);

			if(round & 1) {
				length = 1024 * (j < 10 ? (10 - j) * 4 : 1);

			}

			uint32_t scans = length == SIZE ? OPERATIONS : 3;

			for(uint32_t k = 0; k < scans; ++k) {
				bench(fds[0], round, (k + round) % scans, length, -1);

			}
		}

		for(uint32_t j = 0; j <= 64; ++j) {
			uint32_t n = round & 1 ? 160 - j : 96 + j;
			bench(fds[0], round, LOAD2, 128 * n, -2);
			bench(fds[0], round, LOAD, 256 * n, -2);
			bench(fds[0], round, UTF8, 256 * n, -2);

			if(n <= 144) {
				bench(fds[0], round, LOAD5, 320 * n, -2);

			}

			if(!(n & 1)) {
				bench(fds[0], round, LOAD8, 256 * n, -2);

			}
		}

		for(uint32_t j = 0; j < SIZE / 256; ++j) {
			uint32_t block = round & 1 ? SIZE / 256 - 1 - j : j;
			bench(fds[0], round, UTF8, SIZE, 256 * block + 20);

		}
#endif
	}

	for(uint32_t i = 0; i < 4; ++i) {
		close(fds[i]);

	}

	return fflush(stdout) == EOF;

}
