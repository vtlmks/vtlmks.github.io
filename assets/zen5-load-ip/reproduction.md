---
layout: default
title: "Reproducing the Zen 5 load placement experiment"
permalink: /assets/zen5-load-ip/reproduction/
---

<article markdown="1">

# Reproducing the Zen 5 load placement experiment

[Article]({{ '/2026/12/18/zen-5-load-instruction/' | relative_url }}) · [Assembly source ZIP]({{ '/assets/zen5-load-ip/experiment.zip' | relative_url }})

The assembly experiment uses Linux x86-64, 4 KiB pages, glibc, AVX2, Bash, GCC, GNU binutils and GNU coreutils. It runs offline without elevated privileges or hardware counters. The assembly expects the fixed inputs and scratch buffers in the harness.

## Testing the simdutf converter

Extract [conversion.zip]({{ '/assets/zen5-load-ip/conversion.zip' | relative_url }}) in a separate directory from the assembly experiment. It contains the comparison driver and timing code from [revision 3c8b7d8](https://github.com/vtlmks/zen5-memory-dependency-repro/tree/3c8b7d81d453ad53503a86fc4c1a2bd24297642e), a build script with three additional targets, the patches against the release amalgamation and a Python 3 correctness test. Use Linux x86-64 with glibc, AVX2, BMI1, BMI2, Bash, GCC and G++, curl, unzip, GNU patch, coreutils and taskset.

The [repository at revision a0fef15](https://github.com/vtlmks/zen5-memory-dependency-repro/tree/a0fef1569562f12f9e25e46ec8c6fef62ed15f1e#testing-changes-to-simdutf) also includes these files and the [offline diagnostic](https://github.com/vtlmks/zen5-memory-dependency-repro/tree/a0fef1569562f12f9e25e46ec8c6fef62ed15f1e#offline-cpu-diagnostic). The diagnostic uses the single-page assembly reduction. Its loop differs from the two-page placement experiment below.

The first build downloads [simdutf 9.5.0 singleheader.zip](https://github.com/simdutf/simdutf/releases/download/v9.5.0/singleheader.zip) and verifies its SHA-256 digest. Each build starts from that archive and enables only the Haswell backend. The library used G++ 16.2.0 with `-std=c++17 -O3 -DNDEBUG -fPIC -shared -fno-semantic-interposition`. GCC 16.2.0 compiled the driver at `-O2`. The four driver executables were byte-identical.

```bash
set -eu
./build.sh compare
for v in triplets fixed ahead
do
	./build.sh compare "$v"
done
python3 check-variants.py
```

The `triplets` patch removes the comment delimiters at lines 33831 and 33847 of `simdutf.cpp`. The `fixed` patch adds a zero-mask case after the four table shuffles. The `ahead` patch keeps three future vectors in registers in the steady state and refills the queue after the scalar surrogate path. Each library passed 1,418 cases per byte order, including the measured CJK input, mixed lengths, surrogate boundaries and malformed sequences. Guard pages follow both buffers. Valid inputs get exactly the expected output capacity. Malformed inputs get three bytes per code unit and must return zero.

### Placement trials

Use the CPU and scheduling settings in [Timing and classification](#timing-and-classification). Each launch runs six rounds of all four cases, reversing the order on alternate rounds. The starting build rotates between launches. Each batch calls `simdutf_convert_utf16le_to_utf8` 8,192 times on the same input. It starts at page offset `0x240`. Output starts 1 MiB plus `0x280` or `0x300` from the allocation base. Each training phase converts 160 inputs of 4 MiB each, cycling through 16 buffers.

```bash
set -eu
cpu=9
v=(stock triplets fixed ahead)
for i in {0..9}; do
	for j in {0..3}; do
		t=${v[(i+j)%4]}
		d=build/$t
		if [[ $t == stock ]]; then
			d=build
		fi
		taskset -c "$cpu" \
			"$d/compare" > "$t-$i.csv"
	done
done
```

The CSV fields and two-pair criterion match the assembly placement experiment. No trial recorded a thread context switch in the measured interval. Each digit below counts qualifying trials out of six in one process. `shared` trains through a second mapping of the same file. `same` uses the probe's own entry point. The byte-identical copy and no-training controls each scored 0/60 for every build.

| Build | Shared | Same |
| --- | --- | --- |
| Stock | `66655` `55454` | `46535` `64556` |
| Triplets | `00000` `00000` | `00000` `00000` |
| Fixed | `00000` `00000` | `00000` `00000` |
| Ahead | `00000` `00000` | `00000` `00000` |

For each build, select `case=shared` and take the medians of `before` and `a2` for the original placement and `control` and `b2` for the shifted placement. The 38.2% throughput improvement uses all 60 baseline measurements for each of stock and triplets. The stock post-training comparison separates the 51 rows with `episode=1` from the other nine. The read-ahead example is round 0 of the ninth launch, corresponding to `ahead-8.csv` in the loop above. Its two relative changes were +0.157% and +0.523%.

## Comparing FFUTF and simdutf

This benchmark runs separately, without the ASCII training phase. Use the [FFUTF matrix and build scripts at revision 00e4f4b](https://github.com/vtlmks/ffutf/tree/00e4f4b40b59435fde00caaccd824149026632ac) in a directory called `ffutf` inside the extracted conversion directory. The measured header included changes to other operations. Its UTF-16LE to UTF-8 conversion code matches that revision. The full header SHA-256 was `48c0e656049265e5fa4f5c0586050e2bfb5437a604e64dee3767347944a51f75`.

The matrix needs permission to count user-space CPU cycles with `perf_event_open`. It calls the FFUTF AVX2 kernel directly and the single-backend simdutf library through its public C entry point. The two compilers were GCC 16.2.0 and Clang 23.1.8. The C benchmark including FFUTF uses `-O2` and the C++ library uses `-O3` in all three builds. Use the corresponding compiler executables on the search path.

```bash
set -eu
src=build/triplets
CC=gcc CXX=g++ \
	./ffutf/build-matrix.sh "$src" gg
CC=clang CXX=g++ \
	./ffutf/build-matrix.sh "$src" cg
CC=clang CXX=clang++ \
	./ffutf/build-matrix.sh "$src" cc
for d in gg cg cc; do
	for i in 0 1 2; do
		for j in 0 1; do
			m=$(((i+j)%2))
			taskset -c 9 \
				"$d/matrix-avx2" \
				--profile 2 2 4096 0 0 "$m"
		done
	done
done
```

Each process makes 131,072 calls, checks the returned lengths and compares the final 6,144 output bytes against a scalar conversion. The matrix uses the same page offsets as the original placement, with the output region at 64 MiB instead of 1 MiB. Divide `elapsed_ns` by `repeats` for the times below. G and C denote GCC and Clang, respectively, in FFUTF / simdutf order.

| Build and code | Run 1 | Run 2 | Run 3 |
| --- | ---: | ---: | ---: |
| G/G FFUTF | 237.95 | 239.90 | 240.40 |
| G/G simdutf | 209.84 | 209.55 | 211.58 |
| C/G FFUTF | 189.22 | 192.00 | 190.71 |
| C/G simdutf | 209.55 | 208.89 | 209.65 |
| C/C FFUTF | 189.93 | 193.51 | 192.67 |
| C/C simdutf | 191.41 | 192.21 | 193.17 |

## Running the assembly placement comparison

Extract [experiment.zip]({{ '/assets/zen5-load-ip/experiment.zip' | relative_url }}) into an empty directory on a filesystem that permits execution. Run the following in that directory. Replace 9 with a logical CPU available to the process. Keep the default scheduling policy. Each placement executable opens the two library files in its current directory.

```bash
layouts=(original first second
	constant register)
for layout in "${layouts[@]}"; do
	./build.sh "$layout"
done
for i in {1..8}; do
	for l in "${layouts[@]}"; do
		(
			cd "build/$l" || exit 1
			taskset -c 9 ./split
		) > "$l-$i.csv"
	done
done
```

The [build script]({{ '/assets/zen5-load-ip/build.sh' | relative_url }}) checks the text section's position, size and entry address. It makes a second, byte-identical file. The probe calls the linked library. The [placement harness]({{ '/assets/zen5-load-ip/reduce.h' | relative_url }}) reserves two adjacent pages and replaces only those mappings before each trial. The first page starts at file offset `0x1000`, the second at `0x2000`. The trainer enters at file offset `0x2100`. The input load is at `0x1ffc` except for the `second` build, which puts it at `0x2000`.

The build name selects the instruction layout in [split.S]({{ '/assets/zen5-load-ip/split.S' | relative_url }}). In these five builds the CSV case selects which trainer pages come from the probe's file. The cases are `both`, `first`, `second`, `copy` (neither) and `none` (no training). Each process runs six rounds, alternating forward and reverse order.

```bash
objdump -d -Mintel \
	--start-address=0x1ffc \
	--stop-address=0x2032 \
	build/first/libloops.so
cmp -l -i 4096 -n 8192 \
	build/first/libloops.so \
	build/second/libloops.so
cmp -l -i 4096 -n 8192 \
	build/original/libloops.so \
	build/register/libloops.so
```

Run the comparisons separately. Each `cmp` returns 1 for the expected differences. In the text section, the NOP exchange changes bytes 4093 through 4100 and the register substitution changes only byte 3432, counting from one.

## Timing and classification

The host for all three comparisons was a Ryzen 9 9950X3D, family 26 model 68 stepping 0, microcode `0xb404023`, Linux 7.3.4, performance governor, boost and SMT enabled. The process ran on logical CPU 9 with normal scheduling. Linux listed CPUs 9 to 11 and 25 to 27 as isolated. Logical CPU 25 is the SMT sibling of CPU 9. For the assembly tests, GCC 16.2.0 built a non-PIE C executable at `-O2` and a position-independent assembly library. These wall-clock measurements use `CLOCK_MONOTONIC_RAW`.

The [driver]({{ '/assets/zen5-load-ip/repro.c' | relative_url }}) adapts the training loop and retains the [timing code]({{ '/assets/zen5-load-ip/timeline.h' | relative_url }}) from [revision 3c8b7d8](https://github.com/vtlmks/zen5-memory-dependency-repro/tree/3c8b7d81d453ad53503a86fc4c1a2bd24297642e). The probe input starts at `0x240` in a 2 MiB aligned allocation with transparent huge pages requested. Output starts at 1 MiB plus `0x280` or `0x300`. Four overlapping 16-byte stores per iteration advance the pointer by 48 bytes and write four bytes beyond the final pointer, inside the allocation. Training rotates through 16 separate tiles, with 160 passes of 4 MiB each. Each trial requests a 2 ms sleep and runs 8,192 shifted warmup calls before its baseline. After the post-training pairs it repeats the sleep and warmup and measures the reset pair. The next trial starts with a fresh sleep and warmup. These tests do not check idle residency. The harness keeps a baseline even if it is already slow and uses the reset pair only to report the time after sleep. Neither measurement is compared with an absolute fast-time threshold.

The columns `before,control`, `a1,b1`, `a2,b2` and `reset,reset_control` are pairs of times in ns per call, original placement first. Each batch contains 8,192 calls. The relative change for each pair is 100 × ((a / b) / (before / control) − 1). The program computes `episode` from unrounded values, requiring at least +10% in both pairs. Exclude rows with a nonzero `switches` count. The count starts at the end of the baseline and ends after the second pair. There were no such exclusions in the five-build comparison.

## Qualifying trials by launch

Each digit is the number of qualifying trials out of six in one process, in launch order, grouped into the first and last four launches. The three digits in the same position across a row correspond to the same probe mapping and buffers. All copied and untrained cases had zero qualifying trials.

| Build | Both | First | Second |
| --- | --- | --- | --- |
| `original` | `0000` `0065` | `0100` `0066` | `0000` `0000` |
| `first` | `0660` `0600` | `0550` `1500` | `0000` `0000` |
| `second` | `0000` `6066` | `0000` `0000` | `0000` `6056` |
| `constant` | `0000` `0000` | `0000` `0000` | `0000` `0000` |
| `register` | `0000` `0000` | `0000` `0000` | `0000` `0000` |

The five-build series used one build of each layout and eight fresh process launches per layout. Earlier exploratory runs also showed large variation. For example, an earlier eight-launch series of the original layout produced 38/48 qualifying first-page-only trials, compared with 13/48 here. The earlier series used a different order of builds and omitted the register control. Its results are separate from the table.

## Trainer stride and block size

The following four builds keep the probe fixed and change the trainer. Run each build separately, without a numeric argument to `split`. Rebuilding with the compiler above reproduced every measured assembly library byte for byte. The C executables also matched for `blocks`, `scale` and `spacing`. The placement, observation and single-call stride series used earlier builds of the C driver. Their executables differ from the rebuild.

```bash
for l in trainer blocks scale spacing
do
	./build.sh "$l" || exit 1
	n=8
	if [[ $l == trainer ]]; then
		n=6
	fi
	for ((i=1; i<=n; ++i)); do
		(
			cd "build/$l" || exit 1
			taskset -c 9 ./split
		) > "$l-$i.csv" || exit 1
	done
done
```

These builds reserve 192 MiB plus 4 KiB for training. Input tiles start 6 MiB apart at offset `0x240`. Output tiles start 6 MiB apart at offset `0x300` in a separate region beginning at 96 MiB. Each pass reads 4 MiB from one input tile. The number of passes, tile rotation, probe, alternating case order and two-pair criterion remain unchanged. No trial recorded a thread context switch during the measured interval in these four series.

Each table gives the number of qualifying trials out of all retained trials, followed by one digit per process as above. Read down a column of digits to compare cases in the same process. Each build used a separate set of launches. The repeated cases show how much the counts varied across sets.

### Store stride in a single 4 MiB call

The `trainer` build varies the output pointer increment while the input pointer advances by 32 bytes. The lowercase `s16` shares both pages with the probe. Uppercase `S` cases share the load page and use a separate second page with the indicated increment in bytes. They store 16 bytes per vector. `WIDE` stores 32 bytes and advances 32. `READONLY` replaces the store with a five-byte NOP and advances 16. The `copy` case uses a copy of both original pages. The `none` case omits training.

| CSV case | Trials | By launch |
| --- | ---: | --- |
| `s16` | 6/36 | `0060` `00` |
| `S16` | 6/36 | `0060` `00` |
| `S24` | 6/36 | `0060` `00` |
| `S30` | 5/36 | `0050` `00` |
| `S31` | 6/36 | `0060` `00` |
| `S32` | 0/36 | `0000` `00` |
| `S33` | 6/36 | `0060` `00` |
| `S34` | 3/36 | `0030` `00` |
| `S40` | 6/36 | `0060` `00` |
| `S48` | 3/36 | `0030` `00` |
| `WIDE` | 0/36 | `0000` `00` |
| `READONLY` | 0/36 | `0000` `00` |
| `copy` | 0/36 | `0000` `00` |
| `none` | 0/36 | `0000` `00` |

All qualifying trials in this six-launch series came from the third process. The shifted placement also showed occasional increases. For example, in one `S32` trial it went from 108.28 to 133.51 ns in the second pair while the original time went from 107.37 to 107.60 ns.

### Equal block starts with different store strides

In the `blocks` build, `full` cases process each pass in one call with the indicated store stride. The other trained cases use 4 KiB calls. In `s32b4224`, the store stride is 32 bytes and the distance between output block starts is 4,224 bytes. For zero-based block index k and vector index j within the block, the input offset is 4,096k + 32j and the output offset is 4,224k + 32j. The `copy` case repeats `s31b3968` with the load page from a different file.

| CSV case | Trials | By launch |
| --- | ---: | --- |
| `full16` | 22/48 | `0306` `0616` |
| `full31` | 20/48 | `0106` `0616` |
| `full32` | 0/48 | `0000` `0000` |
| `full33` | 18/48 | `0105` `0516` |
| `s31b3968` | 18/48 | `0105` `0516` |
| `s32b3968` | 17/48 | `0005` `0516` |
| `s32b4064` | 1/48 | `0000` `0010` |
| `s32b4096` | 1/48 | `0000` `0010` |
| `s32b4128` | 0/48 | `0000` `0000` |
| `s32b4224` | 20/48 | `0206` `0615` |
| `s33b4224` | 20/48 | `0106` `0616` |
| `copy` | 0/48 | `0000` `0000` |
| `none` | 0/48 | `0000` `0000` |

### Varying the adjustment at block boundaries

The `scale` and `spacing` builds use a 32-byte store stride for every block case. The number after `b` gives the input block size in bytes. Add the signed number after `d` to get the distance between output block starts. For example, `b4096d-128` and `s32b3968` describe the same address sequence. A negative adjustment can overwrite earlier output while leaving the input untouched. Both builds use a copy of the load page with the `b4096d128` settings for `copy`.

The `scale` build varies the adjustment independently at each block size.

| CSV case | Trials | By launch |
| --- | ---: | --- |
| `full31` | 12/48 | `6600` `0000` |
| `full32` | 0/48 | `0000` `0000` |
| `full33` | 12/48 | `6600` `0000` |
| `b1024d-128` | 3/48 | `3000` `0000` |
| `b1024d-32` | 13/48 | `6601` `0000` |
| `b1024d0` | 6/48 | `6000` `0000` |
| `b1024d32` | 12/48 | `6500` `0010` |
| `b1024d128` | 2/48 | `1100` `0000` |
| `b4096d-128` | 12/48 | `6600` `0000` |
| `b4096d-64` | 6/48 | `5100` `0000` |
| `b4096d-32` | 8/48 | `6000` `0020` |
| `b4096d0` | 7/48 | `6000` `0010` |
| `b4096d32` | 0/48 | `0000` `0000` |
| `b4096d64` | 0/48 | `0000` `0000` |
| `b4096d128` | 13/48 | `6600` `0010` |
| `b16384d-128` | 2/48 | `1000` `0010` |
| `b16384d-32` | 5/48 | `5000` `0000` |
| `b16384d0` | 3/48 | `3000` `0000` |
| `b16384d32` | 0/48 | `0000` `0000` |
| `b16384d128` | 0/48 | `0000` `0000` |
| `copy` | 0/48 | `0000` `0000` |
| `none` | 0/48 | `0000` `0000` |

### Holding the average advance constant

The `spacing` build uses adjustments of zero and ±1/32 of the input block size. Dividing the distance between output block starts by the number of vectors in a block gives 31, 32 or 33 bytes per vector. A 4 MiB pass contains 1,024 calls at 4 KiB and 16 calls at 256 KiB.

| CSV case | Trials | By launch |
| --- | ---: | --- |
| `full31` | 19/48 | `1000` `6066` |
| `full32` | 0/48 | `0000` `0000` |
| `full33` | 18/48 | `0000` `6066` |
| `b4096d-128` | 17/48 | `0000` `6065` |
| `b4096d0` | 12/48 | `0000` `6060` |
| `b4096d128` | 15/48 | `0000` `6063` |
| `b16384d-512` | 0/48 | `0000` `0000` |
| `b16384d0` | 8/48 | `0000` `2060` |
| `b16384d512` | 0/48 | `0000` `0000` |
| `b65536d-2048` | 0/48 | `0000` `0000` |
| `b65536d0` | 4/48 | `0000` `0040` |
| `b65536d2048` | 0/48 | `0000` `0000` |
| `b131072d-4096` | 0/48 | `0000` `0000` |
| `b131072d0` | 0/48 | `0000` `0000` |
| `b131072d4096` | 0/48 | `0000` `0000` |
| `b262144d-8192` | 0/48 | `0000` `0000` |
| `b262144d0` | 1/48 | `0000` `0010` |
| `b262144d8192` | 0/48 | `0000` `0000` |
| `copy` | 0/48 | `0000` `0000` |
| `none` | 0/48 | `0000` `0000` |

## One-second observation windows

```bash
./build.sh observe
for i in {1..4}; do
	(
		cd build/observe || exit 1
		taskset -c 9 ./split
	) > "observe-$i.csv"
done
```

This build uses the same assembly library as the original layout. Each case records a baseline (pair 0), positive-numbered pairs for one second, and a final pair after sleeping (pair −1). Start and end times are milliseconds from the end of training or the equivalent point in an untrained trial. The switch count is incremental. Exclude a trial if any positive-numbered pair records a switch. For each remaining trial, scan the positive-numbered pairs in order. A run of two or more consecutive values of `relative_pct` at or above 10 counts as one episode, with duration measured from the first pair's start to the last pair's end. The program writes the rows after the reset measurement.

The following entries show the number of trials with an episode divided by the number retained in each process.

| Case | 1 | 2 | 3 | 4 |
| --- | ---: | ---: | ---: | ---: |
| Both | 0/6 | 5/6 | 1/4 | 0/6 |
| First | 1/6 | 5/6 | 1/5 | 3/6 |
| Second | 0/6 | 0/6 | 0/5 | 0/6 |
| Copy | 0/6 | 0/6 | 0/5 | 0/6 |
| None | 0/6 | 0/6 | 0/4 | 0/6 |

For the first-page-only case in launch 1, round 0, the first episode started at 602.0589 ms and lasted 398.605 ms. In launch 3, round 0, it started at 0.0001 ms and lasted 1,000.7 ms. The two runs retained the same logical CPU affinity. The experiment measures thread context switches and does not record interrupts, idle residency or activity on the SMT sibling.

The [MIT license]({{ '/assets/zen5-load-ip/LICENSE' | relative_url }}) accompanies the source.

</article>
