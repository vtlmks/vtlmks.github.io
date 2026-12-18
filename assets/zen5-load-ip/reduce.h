// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT

#include <fcntl.h>
#include <unistd.h>

#define PAGE_BYTES 4096
#define ENTRY_OFFSET 0x1100

#ifdef OBSERVE
static struct point samples[1024];
#endif

// [=]===^=[ compare ]==========================================================================[=]
static int32_t compare(void) {
#ifdef TRAINER
	struct trainer cases[] = {
#ifdef SPACING
		{ "full31", PROBE, S31, 4 * MIB, 31 * 131072 },
		{ "full32", PROBE, S32, 4 * MIB, 4 * MIB },
		{ "full33", PROBE, S33, 4 * MIB, 33 * 131072 },
		{ "b4096d-128", PROBE, S32, 4096, 3968 },
		{ "b4096d0", PROBE, S32, 4096, 4096 },
		{ "b4096d128", PROBE, S32, 4096, 4224 },
		{ "b16384d-512", PROBE, S32, 16384, 15872 },
		{ "b16384d0", PROBE, S32, 16384, 16384 },
		{ "b16384d512", PROBE, S32, 16384, 16896 },
		{ "b65536d-2048", PROBE, S32, 65536, 63488 },
		{ "b65536d0", PROBE, S32, 65536, 65536 },
		{ "b65536d2048", PROBE, S32, 65536, 67584 },
		{ "b131072d-4096", PROBE, S32, 131072, 126976 },
		{ "b131072d0", PROBE, S32, 131072, 131072 },
		{ "b131072d4096", PROBE, S32, 131072, 135168 },
		{ "b262144d-8192", PROBE, S32, 262144, 253952 },
		{ "b262144d0", PROBE, S32, 262144, 262144 },
		{ "b262144d8192", PROBE, S32, 262144, 270336 },
		{ "copy", COPY, S32, 4096, 4224 },
		{ "none", PROBE, PROBE, 4096, 2048 },
#elif defined(SCALE)
		{ "full31", PROBE, S31, 4 * MIB, 31 * 131072 },
		{ "full32", PROBE, S32, 4 * MIB, 4 * MIB },
		{ "full33", PROBE, S33, 4 * MIB, 33 * 131072 },
		{ "b1024d-128", PROBE, S32, 1024, 896 },
		{ "b1024d-32", PROBE, S32, 1024, 992 },
		{ "b1024d0", PROBE, S32, 1024, 1024 },
		{ "b1024d32", PROBE, S32, 1024, 1056 },
		{ "b1024d128", PROBE, S32, 1024, 1152 },
		{ "b4096d-128", PROBE, S32, 4096, 3968 },
		{ "b4096d-64", PROBE, S32, 4096, 4032 },
		{ "b4096d-32", PROBE, S32, 4096, 4064 },
		{ "b4096d0", PROBE, S32, 4096, 4096 },
		{ "b4096d32", PROBE, S32, 4096, 4128 },
		{ "b4096d64", PROBE, S32, 4096, 4160 },
		{ "b4096d128", PROBE, S32, 4096, 4224 },
		{ "b16384d-128", PROBE, S32, 16384, 16256 },
		{ "b16384d-32", PROBE, S32, 16384, 16352 },
		{ "b16384d0", PROBE, S32, 16384, 16384 },
		{ "b16384d32", PROBE, S32, 16384, 16416 },
		{ "b16384d128", PROBE, S32, 16384, 16512 },
		{ "copy", COPY, S32, 4096, 4224 },
		{ "none", PROBE, PROBE, 4096, 2048 },
#elif defined(BLOCKS)
		{ "full16", PROBE, PROBE, 4 * MIB, 2 * MIB },
		{ "full31", PROBE, S31, 4 * MIB, 4063232 },
		{ "full32", PROBE, S32, 4 * MIB, 4194304 },
		{ "full33", PROBE, S33, 4 * MIB, 4325376 },
		{ "s31b3968", PROBE, S31, 4096, 3968 },
		{ "s32b3968", PROBE, S32, 4096, 3968 },
		{ "s32b4064", PROBE, S32, 4096, 4064 },
		{ "s32b4096", PROBE, S32, 4096, 4096 },
		{ "s32b4128", PROBE, S32, 4096, 4128 },
		{ "s32b4224", PROBE, S32, 4096, 4224 },
		{ "s33b4224", PROBE, S33, 4096, 4224 },
		{ "copy", COPY, S31, 4096, 3968 },
		{ "none", PROBE, PROBE, 4096, 2048 },
#else
		{ "s16", PROBE, PROBE, 0x300 },
		{ "S16", PROBE, S16, 0x300 },
		{ "S24", PROBE, S24, 0x300 },
		{ "S30", PROBE, S30, 0x300 },
		{ "S31", PROBE, S31, 0x300 },
		{ "S32", PROBE, S32, 0x300 },
		{ "S33", PROBE, S33, 0x300 },
		{ "S34", PROBE, S34, 0x300 },
		{ "S40", PROBE, S40, 0x300 },
		{ "S48", PROBE, S48, 0x300 },
		{ "WIDE", PROBE, WIDE, 0x300 },
		{ "READONLY", PROBE, READONLY, 0x300 },
		{ "copy", COPY, COPY, 0x300 },
		{ "none", PROBE, PROBE, 0x300 },
#endif
	};
	uint32_t count = sizeof(cases) / sizeof(*cases);
	char *paths[] = { "./libloops.so", "./libcopy.so", "./S16.so", "./S24.so", "./S30.so", "./S31.so", "./S32.so", "./S33.so", "./S34.so", "./S40.so", "./S48.so", "./WIDE.so", "./READONLY.so" };
	int files[sizeof(paths) / sizeof(*paths)];

	for(uint32_t i = 0; i < sizeof(paths) / sizeof(*paths); ++i) {
		files[i] = open(paths[i], O_RDONLY);

		if(files[i] < 0) {
			perror(paths[i]);
			exit(EXIT_FAILURE);

		}
	}
#else
	char *names[] = { "both", "first", "second", "copy", "none" };
	uint32_t count = sizeof(names) / sizeof(*names);
	int files[2];
	files[0] = open("./libloops.so", O_RDONLY);

	if(files[0] < 0) {
		perror("libloops.so");
		return EXIT_FAILURE;

	}

	files[1] = open("./libcopy.so", O_RDONLY);

	if(files[1] < 0) {
		perror("libcopy.so");
		close(files[0]);
		return EXIT_FAILURE;

	}

#endif
	char *pages = mmap(NULL, 2 * PAGE_BYTES, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	if(pages == MAP_FAILED) {
		perror("mmap");
		for(uint32_t i = 0; i < sizeof(files) / sizeof(*files); ++i) {
			close(files[i]);

		}

		return EXIT_FAILURE;

	}

#ifdef OBSERVE
	puts("round,case,pair,start_ms,end_ms,aligned,shifted,relative_pct,switches");
#else
	printf("round,case,before,control,a1,b1,a2,b2,relative1_pct,relative2_pct,episode,switches,train_ms,reset,reset_control\n");
#endif

	for(uint32_t round = 0; round < 6; ++round) {
		for(uint32_t i = 0; i < count; ++i) {
			uint32_t id = round & 1 ? count - 1 - i : i;

#ifdef TRAINER
			current = cases[id];
			char *name = current.name;
#else
			char *name = names[id];
#endif

			for(uint32_t page = 0; page < 2; ++page) {
#ifdef TRAINER
				enum code_page copy = page ? current.tail : current.load;
#else
				uint32_t copy = (id >> (1 - page)) & 1;
#endif

				if(mmap(pages + page * PAGE_BYTES, PAGE_BYTES, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_FIXED, files[copy], (page + 1) * PAGE_BYTES) == MAP_FAILED) {
					perror("mmap");
					exit(EXIT_FAILURE);

				}
			}

			convert_ascii = (void *)(pages + ENTRY_OFFSET);
			pause_trial();
			measure(128);
			struct point before = sample_pair();
#ifndef OBSERVE
			uint64_t start = timestamp();
#endif

			if(id != count - 1) {
				for(uint32_t pass = 0; pass < PASSES; ++pass) {
					train(pass);

				}
			}

			uint64_t stop = timestamp();
#ifdef OBSERVE
			uint32_t n = 0;

			do {
				if(n == sizeof(samples) / sizeof(*samples)) {
					fputs("Observation buffer exhausted\n", stderr);
					exit(EXIT_FAILURE);

				}

				samples[n++] = sample_pair();

			} while(samples[n - 1].end - stop < 1000000000ull);

#else
			struct point first = sample_pair();
			struct point second = sample_pair();
#endif
			pause_trial();
			measure(128);
			struct point reset = sample_pair();
			double base = before.aligned / before.shifted;
#ifdef OBSERVE
			for(uint32_t j = 0; j <= n + 1; ++j) {
				struct point *p = !j ? &before : j > n ? &reset : &samples[j - 1];
				uint64_t switches = p->switches - (j > 1 ? samples[j - 2].switches : before.switches);
				double ratio = (p->aligned / p->shifted) / base;
				printf("%u,%s,%d,%.4f,%.4f,%.4f,%.4f,%.5f,%ju\n", round, name, j > n ? -1 : (int32_t)j, ((int64_t)p->start - (int64_t)stop) / 1e6, ((int64_t)p->end - (int64_t)stop) / 1e6, p->aligned, p->shifted, 100 * (ratio - 1), (uintmax_t)switches);

			}
#else
			double one = (first.aligned / first.shifted) / base;
			double two = (second.aligned / second.shifted) / base;
			printf("%u,%s,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.3f,%.3f,%u,%ju,%.3f,%.2f,%.2f\n", round, name, before.aligned, before.shifted, first.aligned, first.shifted, second.aligned, second.shifted, 100 * (one - 1), 100 * (two - 1), (uint32_t)(one >= 1.10 && two >= 1.10), (uintmax_t)(second.switches - before.switches), (stop - start) / 1e6, reset.aligned, reset.shifted);
#endif
		}
	}

	munmap(pages, 2 * PAGE_BYTES);
#ifdef TRAINER
	for(uint32_t i = 0; i < sizeof(files) / sizeof(*files); ++i) {
		close(files[i]);

	}
#else
	close(files[1]);
	close(files[0]);
#endif
	return EXIT_SUCCESS;

}
