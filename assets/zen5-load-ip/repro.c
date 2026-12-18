// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT

#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#ifdef ASSEMBLY
#include <stdint.h>
#include <uchar.h>
extern size_t workload(const char16_t *, size_t, char *);
#define CONVERT workload
#define LIBRARY "libloops"
#define SYMBOL "workload"
#define TRAIN_WORD 0x4141
#define TRAINER_LABEL "trainer"
#define TRAINER_COLUMN "trainer_calls"
#define PROBE_ERROR "Probe stride mismatch\n"
#define TRAIN_ERROR "Trainer output mismatch\n"
#else
#include "simdutf_c.h"
#define CONVERT simdutf_convert_utf16le_to_utf8
#define LIBRARY "libsimdutf"
#define SYMBOL "simdutf_convert_utf16le_to_utf8"
#define TRAIN_WORD 'A'
#define TRAINER_LABEL "ASCII"
#define TRAINER_COLUMN "ascii_calls"
#define PROBE_ERROR "CJK conversion failed\n"
#define TRAIN_ERROR "ASCII conversion failed\n"
#endif

#define MIB (1u << 20)
#define TILES 16
#define PASSES 160
#define INTERVAL 16
#define CALLS 8192

__attribute__((aligned(2097152)))
static char16_t probe[MIB];
#ifdef TRAINER
enum code_page { PROBE, COPY, S16, S24, S30, S31, S32, S33, S34, S40, S48, WIDE, READONLY };

struct trainer {
	char *name;
	enum code_page load;
	enum code_page tail;
#ifdef BLOCKS
	uint32_t input_step;
	uint32_t output_step;
#else
	uint32_t output_offset;
#endif
};

#ifdef BLOCKS
static struct trainer current = { "original", PROBE, PROBE, 4 * MIB, 2 * MIB };
#else
static struct trainer current = { "original", PROBE, PROBE, 0x300 };
#endif
__attribute__((aligned(2097152)))
static char16_t training[TILES * 6 * MIB + 2048];
#else
__attribute__((aligned(2097152)))
static char16_t training[TILES * 5 * MIB];
#endif
static size_t (*convert_ascii)(const char16_t *, size_t, char *);

// [=]===^=[ timestamp ]=========================================================================[=]
static uint64_t timestamp(void) {
	struct timespec t;

	if(clock_gettime(CLOCK_MONOTONIC_RAW, &t)) {
		perror("clock_gettime");
		exit(EXIT_FAILURE);

	}

	return t.tv_sec * 1000000000ull + t.tv_nsec;

}

// [=]===^=[ pause_trial ]=======================================================================[=]
static void pause_trial(void) {
	struct timespec delay = { .tv_nsec = 2000000 };

	while(nanosleep(&delay, &delay)) {
		if(errno != EINTR) {
			perror("nanosleep");
			exit(EXIT_FAILURE);

		}
	}
}

// [=]===^=[ measure ]===========================================================================[=]
static double measure(uint32_t shift) {
	char16_t *input = probe + 0x240 / 2;
	char *output = (char *)probe + MIB + 0x280 + shift;
	size_t total = 0;
	uint64_t start = timestamp();

	for(uint32_t i = 0; i < CALLS; ++i) {
		total += CONVERT(input, 2048, output);

	}

	uint64_t elapsed = timestamp() - start;

	if(total != 6144 * CALLS) {
		fputs(PROBE_ERROR, stderr);
		exit(EXIT_FAILURE);

	}

	return (double)elapsed / CALLS;

}

// [=]===^=[ train ]=============================================================================[=]
static void train(uint32_t pass) {
	uint32_t tile = pass % TILES;
	char16_t *input = training + tile * 3 * MIB + 0x240 / 2;
#ifdef TRAINER
	uint32_t strides[] = { 16, 16, 16, 24, 30, 31, 32, 33, 34, 40, 48, 32, 16 };
	uint32_t widths[] = { 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 32, 0 };
	uint32_t stride = strides[current.tail];
	uint32_t width = widths[current.tail];
#ifdef BLOCKS
	char *output = (char *)training + (TILES * 6 + tile * 6) * MIB + 0x300;
	uint32_t blocks = 4 * MIB / current.input_step;
	uint32_t extent = (blocks - 1) * current.output_step + (current.input_step / 32 - 1) * stride + width;
	size_t bytes = 0;

	for(uint32_t i = 0; i < blocks; ++i) {
		bytes += convert_ascii(input + i * current.input_step / 2, current.input_step / 2, output + i * current.output_step);

	}
#else
	char *output = (char *)training + (TILES * 6 + tile * 6) * MIB + current.output_offset;
	uint32_t extent = (4 * MIB / 32 - 1) * stride + width;
	size_t bytes = convert_ascii(input, 2 * MIB, output);
#endif

	if(bytes != (size_t)stride * (4 * MIB / 32) || (width && (output[0] != 'A' || output[extent - 1] != 'A'))) {
#else
	char *output = (char *)training + (TILES * 6 + tile * 4) * MIB + 0x300;
	size_t bytes = convert_ascii(input, 2 * MIB, output);

	if(bytes != 2 * MIB || output[0] != 'A' || output[bytes - 1] != 'A') {
#endif
		fputs(TRAIN_ERROR, stderr);
		exit(EXIT_FAILURE);

	}
}

#include "timeline.h"

#ifdef REDUCE
#include "reduce.h"
#else

// [=]===^=[ compare ]==========================================================================[=]
static void compare(void) {
	printf("CPU %d, simdutf 9.5.0 Haswell, 4096 B UTF-16LE to 6144 B UTF-8, ns/call\n", sched_getcpu());
	puts("trial   before   +128    after1   after2    +128   return   sleep   change");

	for(uint32_t trial = 1; trial <= 10; ++trial) {
		pause_trial();
		measure(128);
		double before = measure(0);
		double control = measure(128);

		for(uint32_t pass = 0; pass < PASSES; ++pass) {
			train(pass);

		}

		double first = measure(0);
		double second = measure(0);
		double shifted = measure(128);
		double again = measure(0);
		pause_trial();
		measure(128);
		double reset = measure(0);
		printf("%5u %8.1f %7.1f %8.1f %8.1f %7.1f %8.1f %7.1f %+7.1f%%\n", trial, before, control, first, second, shifted, again, reset, 100 * (second / before - 1));

	}
}

#endif

// [=]===^=[ main ]==============================================================================[=]
int main(int argc, char **argv) {
	uint64_t window = 0;
	cpu_set_t cpus;
#ifdef ASSEMBLY
	char16_t text[] = { 0x8000 };
#else
	char16_t text[] = { 0x65e5, 0x672c, 0x8a9e };
#endif
	char16_t *input = probe + 0x240 / 2;

	if(argc > 1) {
		char *end;

		window = strtoull(argv[1], &end, 10);

		if(argc != 2 || argv[1][0] < '0' || argv[1][0] > '9' || !window || window > UINT32_MAX || *end) {
#ifdef REDUCE
			fprintf(stderr, "Usage: %s [positive-observation-ms]\n", argv[0]);
#else
			fputs("Usage: repro [positive-observation-ms]\n", stderr);
#endif
			return EXIT_FAILURE;

		}
	}

	if(sched_getaffinity(0, sizeof(cpus), &cpus) || CPU_COUNT(&cpus) != 1 || sched_getscheduler(0) != SCHED_OTHER) {
		fputs("Run with taskset -c CPU and normal scheduling\n", stderr);
		return EXIT_FAILURE;

	}

#ifdef ASSEMBLY
	if(!__builtin_cpu_supports("avx2")) {
		fputs("Requires AVX2\n", stderr);
#else
	if(!__builtin_cpu_supports("avx2") || !__builtin_cpu_supports("bmi2") || !__builtin_cpu_supports("bmi")) {
		fputs("Requires the simdutf Haswell instruction set\n", stderr);
#endif
		return EXIT_FAILURE;

	}

	if(madvise(probe, sizeof(probe), MADV_HUGEPAGE)) {
		perror("madvise");
		return EXIT_FAILURE;

	}

	for(uint32_t i = 0; i < 2048; ++i) {
		input[i] = text[i % (sizeof(text) / sizeof(*text))];

	}

	memset(training, 0, sizeof(training));

	for(uint32_t tile = 0; tile < TILES; ++tile) {
		char16_t *ascii = training + tile * 3 * MIB + 0x240 / 2;

		for(uint32_t i = 0; i < 2 * MIB; ++i) {
			ascii[i] = TRAIN_WORD;

		}
	}

#ifdef REDUCE
	if(!window) {
		measure(0);
		measure(128);
		return compare();

	}

#endif
	// NOTE(peter): Separate loader namespaces give the trainer and probe distinct instruction addresses.
	void *library = dlmopen(LM_ID_NEWLM, LIBRARY ".so", RTLD_NOW | RTLD_LOCAL);

	if(library) {
		convert_ascii = dlsym(library, SYMBOL);

		if(convert_ascii) {
			measure(0);
			measure(128);

			if(window) {
				size_t capacity = window + PASSES / INTERVAL + 4;
				struct point *points = calloc(capacity, sizeof(*points));

				if(points) {
					puts("mode,phase," TRAINER_COLUMN ",start_ms,from_train_end_ms,pair_ms,aligned_ns,shifted_ns,relative_pct,switches,streak");
					timeline(points, capacity, window * 1000000, PASSES);
					timeline(points, capacity, window * 1000000, INTERVAL);
					free(points);

				} else {
					perror("calloc");
					dlclose(library);
					return EXIT_FAILURE;

				}

#ifndef REDUCE
			} else {
				compare();

#endif
			}

			dlclose(library);
			return EXIT_SUCCESS;

		} else {
			fprintf(stderr, "dlsym: %s\n", dlerror());

		}

		dlclose(library);

	} else {
		fprintf(stderr, "dlmopen: %s\n", dlerror());

	}

	return EXIT_FAILURE;

}
