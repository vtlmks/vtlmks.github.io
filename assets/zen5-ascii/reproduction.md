---
layout: default
title: "Reproducing the Zen 5 ASCII and UTF-8 measurements"
permalink: /assets/zen5-ascii/reproduction/
---

<article markdown="1">

# Reproducing the Zen 5 ASCII and UTF-8 measurements

[Article]({{ '/2026/12/18/utf8-validation-zen-5/' | relative_url }}) · [Download the standalone experiment]({{ '/assets/zen5-ascii/experiment.zip' | relative_url }}) · [Raw CSV files]({{ '/assets/zen5-ascii/measurements.zip' | relative_url }})

The archive contains [scan.c]({{ '/assets/zen5-ascii/scan.c' | relative_url }}), [build.sh]({{ '/assets/zen5-ascii/build.sh' | relative_url }}), the [validator patch]({{ '/assets/zen5-ascii/reentry.patch' | relative_url }}), the [FFUTF header]({{ '/assets/zen5-ascii/utf8_utf16le.h' | relative_url }}), [plot.py]({{ '/assets/zen5-ascii/plot.py' | relative_url }}), the [MIT license]({{ '/assets/zen5-ascii/LICENSE.txt' | relative_url }}) and the recorded measurements. The header comes from [FFUTF revision 00e4f4b](https://github.com/vtlmks/ffutf/blob/00e4f4b40b59435fde00caaccd824149026632ac/utf8_utf16le.h). The build checks its SHA-256 digest. The standalone experiment needs no simdutf installation.

## Inspect the published results

Run these commands in a new directory containing the downloaded archive. The plotting script uses the Python 3 standard library. It prints per-call statistics for the 32 KiB scans, selected character positions and accent layouts, then writes the ten SVG files in the current directory.

```sh
unzip experiment.zip
python3 plot.py
```

The figures are available individually in light and dark versions.

* Scans of 32 KiB of ASCII ([light]({{ '/assets/zen5-ascii/scans-light.svg' | relative_url }}), [dark]({{ '/assets/zen5-ascii/scans-dark.svg' | relative_url }}))
* Branch misses by loop trip count ([light]({{ '/assets/zen5-ascii/trips-light.svg' | relative_url }}), [dark]({{ '/assets/zen5-ascii/trips-dark.svg' | relative_url }}))
* Per-group ASCII test and two accumulators ([light]({{ '/assets/zen5-ascii/ascii-light.svg' | relative_url }}), [dark]({{ '/assets/zen5-ascii/ascii-dark.svg' | relative_url }}))
* Position of the two-byte character ([light]({{ '/assets/zen5-ascii/position-light.svg' | relative_url }}), [dark]({{ '/assets/zen5-ascii/position-dark.svg' | relative_url }}))
* Placement of 64 accents ([light]({{ '/assets/zen5-ascii/placement-light.svg' | relative_url }}), [dark]({{ '/assets/zen5-ascii/placement-dark.svg' | relative_url }}))

## Collect new measurements

The test system was a Ryzen 9 9950X3D, family 26, model 68, stepping 0, microcode `0xb404023`, running Linux 7.3.4-arch1-1. CPU 9 has a 48 KiB, 12-way L1 data cache and shares its core with logical CPU 25. Linux reported CPUs 9 to 11 and 25 to 27 in the isolated CPU list. The benchmark ran on CPU 9 under `SCHED_OTHER`, with the performance governor and boost enabled. The buffer starts at page offset `0x240`.

Use Linux on x86-64 with AVX-512 VBMI, POPCNT and access to hardware performance counters through `perf_event_open`. The build uses Bash, GNU patch and sha256sum. The compiler was Clang 23.1.8 with `-std=c99 -O2 -Wall -Wextra -Werror -fPIE -pie`. The vector functions select their instruction sets with target attributes. Choose an available logical CPU on the test machine.

```sh
set -eu
cpu=9
CC=clang ./build.sh
mkdir repeat
for i in 1 2 3; do
	taskset -c "$cpu" chrt --other 0 ./scan > "repeat/series$i.csv"
done
for i in 1 2 3; do
	taskset -c "$cpu" chrt --other 0 ./scan-fixed > "repeat/fixed$i.csv"
done
for i in 1 2 3; do
	taskset -c "$cpu" chrt --other 0 ./scan-ascii > "repeat/ascii$i.csv"
done
for i in 1 2 3; do
	order="layout reentry"
	if [ "$i" = 2 ]; then
		order="reentry layout"
	fi
	for v in $order; do
		taskset -c "$cpu" chrt --other 0 "./scan-$v" > "repeat/$v$i.csv"
	done
done
cd repeat
zip -q repeat.zip series?.csv fixed?.csv ascii?.csv layout?.csv reentry?.csv
python3 ../plot.py repeat.zip
```

Inspect the generated loops with `objdump -d -Mintel scan`, `objdump -d -Mintel scan-fixed` and `objdump -d -Mintel scan-ascii`. The fixed-address version should load from the same base with constant displacements on every iteration. Code layout and the sequence of calls matter when comparing branch misses. Keep the sweeps separate even where they use identical input lengths.

The recorded executables had these SHA-256 digests.

```text
ef332a83a063f309e2639fced3a96cf223b2227360775d1e86b3112c239f9e40  scan
0a9c676a026a0051951f9099498f466d825708a73783ad2b479939d3bd660e7f  scan-fixed
fade20b3d20fb570d93b909df0bdcd424ede1489c82902057e53da33c1e08a13  scan-ascii
f95b01c205c7b84f77107f8613c595902d9d4cbccd26ea1c2f79802901f9ba9c  scan-layout
54c20aa6be0a6ed2517534c965bbf8747a469ce64767e2ccb6d7400e04f0605a  scan-reentry
```

## Reading the CSV files

Each launch starts with 262,144 untimed validation calls on 32 KiB. Each row represents 32 warmup calls followed by a timed batch of `floor(33554432 / size)` calls. Only the latter contribute to the recorded totals. The harness checks the sum of all returned results against the expected value. It also checks rejection of a dangling UTF-8 lead byte before collecting measurements.

The three `series` files contain 6,690 rows in total. The three `fixed` files contain 1,470 and the three `ascii` files contain 1,950. Each point occurs once per round for five rounds per launch. The sweep direction alternates. The `accent` column identifies the experiment.

* **−1** selects the size sweep. The first figure uses only the 32,768-byte rows. The order of the functions rotates each round. The `utf8` case calls the complete AVX-512 validator. The other functions are controls for these specific sizes and inputs.
* **−2** selects the advancing loops. Divide `size` by 128 for `load2`, 256 for `load` and `utf8`, 320 for `load5`, or 512 for `load8` to obtain iterations per call. The figure shows 120 through 144 iterations for the three advancing loops with a common upper transition.
* **−3** selects the fixed-address loops. The `size` field counts bytes loaded including repeated reads. Divide by 256 for `load` or 320 for `load5`.
* **−4** compares the standalone per-group ASCII test (`ascii`) and two accumulators (`paired`) in a separate executable. Divide `size` by 256 to get the trip count. The per-group test runs first in rounds 0, 1 and 4, and second in rounds 2 and 3. Each round measures both loops at a given length before advancing.
* **−5 through −38** select the 34 layouts of 64 accents in the `layout` and `reentry` files, with 510 rows per implementation. The space-separated `positions` column records all 64 starting offsets.
* **Nonnegative** values are byte offsets. The two bytes at that offset and the next are replaced with `c3 a9` for one batch, including its warmup. The original bytes are restored before the next position.

Divide `ns`, `cycles`, `instructions`, `branches` and `misses` separately by `calls`. Time comes from `CLOCK_MONOTONIC_RAW`. The four user-mode hardware counters run in one group. Their reads bracket the two timestamp calls. The program fails if the group is multiplexed or never runs. The archive includes every batch from the three launches of each measured binary.

The three `pilot` extracts preserve the four-load results at 32 KiB from an earlier build with fewer controls. Fourteen batches took 256 to 258 cycles per call and one took 277.7 cycles with 1.04 branch misses per call. Code layout and call order both changed between builds. The included source reproduces the final experiment. The pilot rows are separate evidence of variability and do not enter the figures.

For the first figure, split the 32 KiB `utf8` batches at 0.5 branch misses per call before calculating medians. That threshold lies in the gap between the observed groups. The other scans use all 15 batches. The trip-count and character-position figures show the median and minimum to maximum range at each point. To compute decimal GB/s, divide input bytes by median nanoseconds per call. Divide median cycles by median nanoseconds to estimate effective GHz. The 97.4% figure is 32,768 divided by the product of 128 bytes per cycle and 262.82 cycles.

## Comparing the standalone ASCII tests

The headline measurement uses the 15 rows for `paired` at `size=32768` in the three `ascii` files. Their median cycles per call were 256.419921875 and their median time was 45.3095703125 ns. Dividing the 256-cycle lower bound by the measured cycles gives 99.84%. The elapsed time gives 723.2 GB/s. The `paired` rows in the `series` files belong to the original executable and are reported separately.

To reproduce the range for 24 to 34 KiB, use the same calculation at every length from 96 through 136 groups. For each group count `n`, divide `2 * n` by the median cycles per call at that length. Take the smallest and largest of the 41 resulting ratios. The first point outside that interval is 137 groups.

The ASCII figure uses the full sweep, including all 15 batches at each point. For the cycle panels, subtract twice the trip count from cycles per call. For the comparison at 32 KiB in the text, report the per-group batches separately on either side of 0.5 misses per call. The original size sweep and the separate ASCII sweep used different binaries. In the recorded builds, the 83 bytes of `ascii` and 92 bytes of `paired` matched exactly between binaries, with each function starting 80 bytes earlier relative to the image base in `scan-ascii`.

For the comparison at low miss rates, keep a length only if all 30 batch averages at that length fall below 0.5 misses per call. This selects 96, 97, 103, 104, 109, 123, 129 and 131 groups. At each length subtract the median cycles per call for `paired` from the median for `ascii`. To check the sign under each call order, repeat the subtraction separately for rounds 0, 1 and 4 and for rounds 2 and 3. At 129 groups both loops ran at an effective 5.66 GHz.

## Placement of 64 accents

The build compiles the original header into `scan-layout` and applies `reentry.patch` to a stream of that same header for `scan-reentry`. Both use the same `PLACEMENT` workload. The standalone ASCII tests and the single-character position sweep retain their original binaries.

For each row, calculate the layout number as `-5 - accent`. Layout 0 has start positions `20 + 512 * i` and layout 1 has positions `20 + 2 * i` for `i` from 0 through 63. Layouts 2 through 33 keep byte 20 fixed and use xorshift32 seeded with `0x9e3779b9 * (layout + 1)` modulo 2³². Candidate starts range from 22 through 32,766. Reject a start if either byte overlaps an existing accent. The generator runs before the timed batch. Each layout is identical across rounds, launches and implementations.

Compute the median time per call separately for each layout across 15 batches. The random bars use the median of those 32 medians. The random range spans the smallest and largest layout medians. With ASCII re-entry, 321 of the 480 random batches recorded fewer than 0.5 branch misses per call and 159 recorded at least 0.5. Splitting at that threshold and taking the same median across the 32 layouts gives 198.07 and 200.36 ns respectively. Both groups are included in the plotted distribution.

The plotting script rebuilds each input from the recorded offsets. Starting at byte 64 it checks each 256-byte group together with the preceding three bytes. After a successful ASCII test it advances by 512 bytes while the next 512 bytes are all ASCII. The strips show which checks advanced the pointer, omitting failed probes. They cover 127 groups of 256 bytes. The two random examples illustrate different lengths of ASCII runs with the same number of groups requiring full checks. No path counters were inserted into the timed loops.

## Original FFUTF matrix

The three `matrix` files contain the aligned 32 KiB ASCII validation rows from separate launches of the existing FFUTF matrix. Each file retains both implementations in trial order. The article uses only the five `ffutf` rows per launch. Each trial timed 128 calls. Divide `elapsed_ns` and `cycles` by `repeats` and take the two medians across the 15 trials. These rows are independent of all five figures.

To reproduce that comparison separately, use the [FFUTF benchmark sources](https://github.com/vtlmks/ffutf/tree/00e4f4b40b59435fde00caaccd824149026632ac) and the amalgamated simdutf.cpp and simdutf.h from [simdutf 9.5.0](https://github.com/simdutf/simdutf/releases/tag/v9.5.0). Run the following in the FFUTF source directory with Clang 23.1.8 and G++ 16.2.0. Set `SIMDUTF_DIR` to the directory containing the two amalgamated files.

```sh
CC=clang CXX=g++ ./build-matrix.sh "$SIMDUTF_DIR" matrix-build
for i in 1 2 3; do
	taskset -c 9 chrt --other 0 ./matrix-build/matrix-avx512 |
		head -n 491 | tail -n 10 > "case$i.csv"
done
```

The first 491 lines include the header and end with the ten rows for this case. The archived extracts include the original column names.

</article>
