---
layout: post
title: "From ASCII to UTF-8 at the limits of Zen 5’s L1 data cache"
date: 2026-12-18
---

On one core of a Ryzen 9 9950X3D, an AVX-512 loop took **256.42 cycles** to verify that all 32 KiB of an L1-resident buffer were ASCII. Reading those bytes alone requires at least 256 cycles at [Zen 5’s maximum rate of two 512-bit loads per cycle](https://hc2024.hotchips.org/assets/program/conference/day2/24_HC2024.AMD.Cohen.Subramony.final.pdf#page=5). The ASCII test sustained **99.84%** of that rate, inspecting **127.79 bytes per cycle**, or **723.2 GB/s** at an effective 5.659 GHz with boost enabled.

A UTF-8 validator can accept the entire buffer as soon as the ASCII test succeeds. When the test fails, the validator needs to locate and check the multibyte sequences. In FFUTF, a single `é` at byte 20 of a 32 KiB buffer reduced validation throughput to **96.3 GB/s**. The validator kept checking for multibyte sequences long after it had passed the only one.

I adapted the ASCII test so that FFUTF could resume scanning at high speed within the same buffer. On a 32 KiB input with 64 consecutive copies of `é` starting at byte 20 and ASCII everywhere else, the change reduced validation time from **338.17 to 50.96 ns**. The modified validator processed that input at **643.1 GB/s**, a **6.64× speedup**.

## Checking 512 cache lines with one mask test

The [standalone ASCII test]({{ '/assets/zen5-ascii/scan.c' | relative_url }}) uses two independent accumulators. Each starts at zero. For aligned input in multiples of 256 bytes, Clang 23.1.8 generated this loop and final test. The byte offset in `rax` starts at zero.

```asm
scan:
	vmovdqa64   zmm2, [rdi+rax]
	vmovdqa64   zmm3, [rdi+rax+0x80]
	vpternlogd  zmm0, zmm2, [rdi+rax+0x40], 0xfe
	vpternlogd  zmm1, zmm3, [rdi+rax+0xc0], 0xfe
	add         rax, 256
	cmp         rax, rsi
	jb          scan

	vpord       zmm0, zmm0, zmm1
	vpmovb2m    k0, zmm0
	xor         eax, eax
	kortestq    k0, k0
	sete        al
```

With the immediate `0xfe`, each `VPTERNLOGD` ORs three inputs. One is the previous value of the accumulator, one comes from an explicit load and the third comes from the instruction’s memory operand. The two instructions cover four cache lines per iteration. Neither needs the other’s result.

After 128 iterations, `VPORD` combines the accumulators. Any high bit set anywhere in the 32 KiB survives in one of 64 byte lanes. `VPMOVB2M` extracts those high bits and the function returns true if the mask is zero. Each iteration has only the loop branch. The final mask preserves no record of which cache line contained a high bit.

The two accumulators break a dependency chain. Directing both ternary ORs to one register makes the second wait for the first, and the next iteration wait for the second. In an executable containing both versions, using two accumulators reduced the time from **339.21 to 276.98 cycles** at 32 KiB. The two versions retired 914 and 916 instructions respectively and recorded 1.03 and 1.06 branch misses per call.

The same two-accumulator loop took **256.42 cycles** in a separate sweep, where it recorded just 0.010 branch misses per call. All fifteen batches at 32 KiB fell between 256.34 and 256.50 cycles per call. Across all 41 lengths from 24 to 34 KiB in 256-byte steps, the two-accumulator loop’s median throughput at each length ranged from **99.82% to 99.89%** of the load limit. At 34 KiB plus 256 bytes, it dropped to **93.93%**.

## Preserving the position of a failed ASCII test

FFUTF needs to know where to begin checking multibyte sequences. Reducing the entire buffer to one mask would require a second pass to find the first group containing a non-ASCII byte. Instead, the validator tests four cache lines at a time. When the test fails, the input pointer still points to the start of those 256 bytes.

For aligned input, Clang 23.1.8 generated the following loop for the ASCII prefix of the validator. The two memory operands in the logical instructions supply the third and fourth cache lines.

```asm
scan:
	vmovdqu64   zmm0, [rdi]
	vmovdqu64   zmm1, [rdi+0x40]
	vpternlogd  zmm1, zmm0, [rdi+0x80], 0xfe
	vporq       zmm1, zmm1, [rdi+0xc0]
	vpmovb2m    k0, zmm1
	kortestq    k0, k0
	jne         non_ascii
	add         rdi, 256
	add         rsi, -256
	cmp         rsi, 255
	ja          scan
```

The two logical instructions OR corresponding bytes from all four lines. Any high bit survives into the mask. A zero mask establishes that all 256 bytes are valid UTF-8. Each iteration computes its own mask, so the vector result from one group is independent of the next.

The [FFUTF benchmark matrix](https://github.com/vtlmks/ffutf/blob/00e4f4b40b59435fde00caaccd824149026632ac/matrix.c) measured 269.85 cycles, or 48.45 ns per call, for UTF-8 validation of 32 KiB of aligned ASCII. At **676 GB/s**, that left about 14 cycles above the minimum load time.

To measure how much time those instructions add to a load loop, I put the same [AVX-512 validator](https://github.com/vtlmks/ffutf/blob/00e4f4b40b59435fde00caaccd824149026632ac/utf8_utf16le.h#L799-L940) and several load loops in one executable. Each function reads the same aligned buffer on each call. The load loops pass their vectors to an empty inline assembly statement so that Clang retains the loads without having to compute a checksum. The input stays hot in the core's 48 KiB L1 data cache. All throughput figures count input bytes inspected per second on one thread.

The matrix repeats an ASCII HTTP header. For the scan comparisons and the single-character experiment I repeated a 64-byte JSON record, including its final line feed. At 32 KiB the input contains 512 records. This gives the other scans useful properties to compute and makes it possible to move a multibyte character between records without changing the length of the input.

```json
{"id":12345,"name":"abcdefghij","ok":true,"tags":["one","two"]}
```

I pinned the process to logical CPU 9 with normal scheduling and boost enabled. Each of three launches ran five rounds in varying order. A timed batch at 32 KiB comprised 1,024 calls, following 32 warmup calls. I measured elapsed time and counted user-mode core cycles, retired instructions, branches and branch misses for the batch. The per-call counts include the calling loop. Unless split by behavior below, the reported values are medians of the 15 batch averages.

<figure>
<a href="{{ '/assets/zen5-ascii/scans-light.svg' | relative_url }}">
<picture>
<source media="(prefers-color-scheme: dark)" srcset="{{ '/assets/zen5-ascii/scans-dark.svg' | relative_url }}">
<source media="(prefers-color-scheme: light)" srcset="{{ '/assets/zen5-ascii/scans-light.svg' | relative_url }}">
<img style="width: 100%" src="{{ '/assets/zen5-ascii/scans-light.svg' | relative_url }}" alt="The eight-load loop takes 256 cycles. UTF-8 validation takes 263 or 292 cycles. Counting line feeds takes 513 cycles.">
</picture>
</a>
<figcaption>In the original executable, the two UTF-8 bars separate batches with fewer than 0.5 branch misses per call from those with at least 0.5. All counting variants also check for non-ASCII bytes. Select the figure for the full-size SVG.</figcaption>
</figure>

The eight-load loop took **256.38 cycles**. For the twelve batches with low branch miss rates, FFUTF’s median time to validate the same input was **262.82 cycles**, just 6.44 cycles more. That leaves slightly over two cycles per 256-byte group, including entry, exit and call overhead. The validator reached **97.4%** of the load limit, or 124.68 bytes per cycle. At an effective 5.49 GHz, the measured 47.83 ns per call corresponds to 685 GB/s.

## How much work fits alongside the loads

The other scans in the figure show how the cost changes with the information the loop has to retain. A signed byte minimum can answer two questions in one pass. A negative minimum indicates a non-ASCII byte. Otherwise a minimum below 32 indicates an ASCII control character. This scan took 292.45 cycles, or 615 GB/s. The four-load reference and the minimum scan both recorded about one branch miss per call.

Counting line feeds while checking for ASCII required 513.36 cycles. Clang generated a byte comparison, mask transfer to a general-purpose register and population count for each vector. I also tried four independent vectors of byte counters followed by a horizontal sum. Each lane receives at most 128 increments on this input, so it fits in one byte. Clang generated `VPCMPEQB`, `VPMOVM2B` and `VPSUBB` for the update. The instruction count fell from 3,221 to 2,730, but the time increased to 625.59 cycles.

The same counting loop can look for six JSON punctuation bytes instead of a line feed. The low six bits of each byte index a 64-byte table with `VPERMB`. The six characters `{ } [ ] : ,` have distinct indices, and comparing the selected byte with the original rejects aliases. This counts candidates, including punctuation inside strings. A parser would still have to distinguish string contents. The extra permutation per cache line added 512 retired instructions and **22.14 cycles** per call, a 4.3% increase over counting line feeds.

## Measuring the cost of testing each group

The eight-load loop and the standalone ASCII test in the separate sweep differed by just 0.04 cycles, less than the spread of the ASCII batches alone. To see how much the choice of reference matters, I also compared FFUTF with a loop that loads four cache lines per iteration, matching the validator’s ASCII path.

The four-load loop took 278.22 cycles to read 32 KiB. It retired 910 instructions and 132 branches per call, compared with 1,446 instructions and 265 branches for UTF-8 validation. Yet the validator finished about 15 cycles earlier in twelve batches and about 14 cycles later in the other three.

In each launch, validation ran first among the 32 KiB cases in the third round. Those three batches took 291.5 to 292.9 cycles with 0.84 to 1.04 branch misses per call. The other twelve took 261.5 to 264.0 cycles with a median of 0.006 misses. The four-load loop recorded 1.03 misses per call. The roughly 30-cycle swing in validation time was more than four times the gap between the faster batches and the eight-load reference.

The time spent in the reference loop was itself sensitive to the number of iterations. In a length sweep, the four-load loop took 278.46 cycles to read 32 KiB in 128 iterations. At 130 iterations it read **512 more bytes in 18 fewer cycles**. Even the slowest batch at 130 iterations took fewer cycles per call than the fastest at 128. Branch misses fell from 1.033 to 0.006 per call.

The reverse happened a few iterations later. Adding one 256-byte group to the input increases the minimum load time by two cycles. Going from 136 to 137 iterations increased the four-load loop's measured time from 272.25 to 291.26 cycles. Its branch miss count rose from 0.003 to 1.003 per call. Increasing the loop body to five loads per iteration moved the rise in branch misses from 35,072 to 43,840 bytes. Both loops reached it at iteration count 137.

To remove the growing footprint altogether, I compiled a second version that rereads the same four or five lines on every iteration. A compiler barrier keeps those loads inside the loop. The number of iterations still varies, while the addresses stay fixed throughout the call.

<figure>
<a href="{{ '/assets/zen5-ascii/trips-light.svg' | relative_url }}">
<picture>
<source media="(prefers-color-scheme: dark)" srcset="{{ '/assets/zen5-ascii/trips-dark.svg' | relative_url }}">
<source media="(prefers-color-scheme: light)" srcset="{{ '/assets/zen5-ascii/trips-light.svg' | relative_url }}">
<img style="width: 100%" src="{{ '/assets/zen5-ascii/trips-light.svg' | relative_url }}" alt="The advancing loops show a rise in branch misses at 137 iterations. The fixed-address loops show a rise at 135 and 136 iterations.">
</picture>
</a>
<figcaption>Each point is the median branch miss count across 15 batches. Vertical lines span the observed range. The fixed-address loops read only 256 or 320 distinct bytes. Select the figure for the full-size SVG.</figcaption>
</figure>

The four-load loop over a fixed 256 bytes went from 268.23 cycles at 134 iterations to 286.69 at 135. The five-load loop over 320 bytes went from 337.78 cycles at 135 iterations to 353.32 at 136. Both transitions coincided with roughly one additional branch miss per call. A growing working set was unnecessary to produce the increase.

The advancing four-load loop also showed elevated misses at 121 to 124 and 127 to 129 iterations. At 137 iterations the validator itself showed both behaviors. Twelve batches took 305.8 to 312.3 cycles with about one miss per call. Three took 279.9 to 288.2 cycles with almost none.

## Two ways to scan an ASCII run

To choose how often to test for non-ASCII bytes, I compared the two-accumulator loop directly with a standalone version of FFUTF’s per-group test. In the original executable, testing each group took **264.96 cycles**, 12.02 fewer than accumulating across the whole buffer. The per-group test recorded **0.009 branch misses per call**, compared with **1.064** for the accumulators.

To find lengths at which both loops recorded few misses, I varied the length from 96 to 160 groups of 256 bytes and ran the two tests back to back at each length. I varied which test ran first across rounds. The two functions compiled to exactly the same bytes as in the original executable. Their addresses and the surrounding benchmark code changed.

At 128 groups, the same 32 KiB as before, **the ranking reversed**. The two accumulators now took the 256.42 cycles reported at the beginning, with 0.010 misses per call. In fourteen of the fifteen batches, the per-group test recorded at least 0.5 misses per call. The medians for those fourteen were 292.04 cycles and 1.034 misses per call. The remaining batch took 269.62 cycles with 0.010 misses per call.

<figure>
<a href="{{ '/assets/zen5-ascii/ascii-light.svg' | relative_url }}">
<picture>
<source media="(prefers-color-scheme: dark)" srcset="{{ '/assets/zen5-ascii/ascii-dark.svg' | relative_url }}">
<source media="(prefers-color-scheme: light)" srcset="{{ '/assets/zen5-ascii/ascii-light.svg' | relative_url }}">
<img style="width: 100%" src="{{ '/assets/zen5-ascii/ascii-light.svg' | relative_url }}" alt="The per-group test repeatedly switches between near-zero and roughly one branch miss per call. The two-accumulator loop stays close to the load limit through 136 groups in the median.">
</picture>
</a>
<figcaption>The cycle panels subtract the minimum load time of two cycles per 256-byte group. The lines connect medians and the vertical bars show the full range of the 15 batches. Select the figure for the full-size SVG.</figcaption>
</figure>

Adding one group brought both loops close to the load limit. At 129 groups, reading the input requires at least 258 cycles. The per-group test took **259.44 cycles** with 0.009 misses per call. The two accumulators took **258.44 cycles** with 0.010 misses per call.

Eight lengths had fewer than 0.5 misses per call in every batch of both loops. The highest observed rate among those batches was 0.070. At all eight lengths the two accumulators were faster by **1.00 to 2.04 cycles** when comparing medians. The accumulators also led at all eight lengths when I split the results by which test ran first.

At 137 groups the two-accumulator loop went from 272.29 to 291.72 cycles as branch misses rose from 0.003 to 1.003 per call. The minimum load time increased by only two cycles. From 137 through 160 groups, both loops recorded about one miss per call in every batch. The two accumulators were still 15.24 to 17.75 cycles faster. A single fixed penalty per miss cannot account for both sets of results. The counters cover the whole call sequence and do not identify which branch missed or how much work overlapped its recovery.

At the eight lengths with consistently low miss rates, testing each group preserved the position of a failed test for one or two extra cycles per buffer. On mixed input, what the validator does after that test fails can cost more than a thousand cycles.

## How one character changes the cost of the remaining input

To isolate the effect of the first non-ASCII byte, I replaced the two bytes `ab` in one name with the UTF-8 bytes `c3 a9` for `é`. Moving that replacement four records at a time kept its position within a 256-byte group fixed. Every input had the same byte frequencies, the same length and the same valid result.

<figure>
<a href="{{ '/assets/zen5-ascii/position-light.svg' | relative_url }}">
<picture>
<source media="(prefers-color-scheme: dark)" srcset="{{ '/assets/zen5-ascii/position-dark.svg' | relative_url }}">
<source media="(prefers-color-scheme: light)" srcset="{{ '/assets/zen5-ascii/position-light.svg' | relative_url }}">
<img style="width: 100%" src="{{ '/assets/zen5-ascii/position-light.svg' | relative_url }}" alt="Validation time declines from about 1,880 to 291 cycles as one occurrence of é moves from the first to the last 256-byte group.">
</picture>
</a>
<figcaption>Each of the 128 positions places the first byte of é at offset 20 within a different group. The line connects the measured medians. Vertical lines show the full range. Select the figure for the full-size SVG.</figcaption>
</figure>

With `é` at byte 20, validation took 1,838 to 1,925 cycles. At byte 32,532 it took 290.9 to 291.3 cycles. Median throughput rose from **96.3 to 617.4 GB/s**, a factor of 6.4 with exactly two non-ASCII bytes in either case. At the early position two launches recorded about one branch miss per call and the third about two. Their cycle ranges overlapped.

In the original validator, the first group with a high bit set ends the ASCII loop. For more than 1,024 bytes remaining, FFUTF checks the first 64 bytes of that group and continues in 64-byte steps. For each subsequent vector it also reads overlapping windows starting one, two and three bytes earlier. Those bytes determine where continuation bytes are required and constrain the second byte of a multibyte sequence. This loop continues to the end of the buffer, even if the rest is entirely ASCII.

Moving the character forward by 256 bytes therefore exchanges four iterations of the general loop for one iteration of the ASCII loop. From offset 20 through 31,508, **every step removed 77 retired instructions** from the median count per call. Moving from byte 4,116 to byte 20,500, for example, removed 4,928 instructions and reduced the time from 1,649 to 876 cycles.

The last four positions take a separate path because at most 1,024 bytes remain when the ASCII loop exits. This path accumulates errors across blocks. At the transition from offset 31,508 to 31,764 the instruction count actually rose from 1,877 to 1,937 while execution time changed by less than one cycle.

## Returning to the ASCII loop

With a single `é` at byte 20, the original validator finishes checking the only multibyte sequence in the first 64 bytes. All 32,704 remaining bytes are ASCII. To recover the throughput of the prefix loop, the validator needs a way to recognize when it can safely resume scanning for high bits.

I changed the [AVX-512 validator]({{ '/assets/zen5-ascii/reentry.patch' | relative_url }}) to test each 256-byte group in the general loop together with the preceding three bytes. Even if the entire group is ASCII, a lead byte at the end of the preceding group could still require a continuation byte. A high bit anywhere in this window sends the group through the full UTF-8 checks. The modified loop combines the error masks from four 64-byte vectors into one branch. The original loop tested each vector separately.

Once the test succeeds, the preceding 256 bytes are known to be ASCII. The validator can now use the two independent accumulators from the standalone test. I limited each reduction to **512 bytes** so that a failed test leaves the validator close to the next multibyte character. If either half contains a high bit, the input pointer stays at the start of those 512 bytes and the validator resumes checking 256-byte groups.

## The same 64 accents in different positions

To separate the effect of character placement from the length of the ASCII prefix, I fixed the first `é` at byte 20. Each 32 KiB buffer contained exactly 64 copies of `é` and 32,640 copies of `x`. I placed the accents 512 bytes apart, packed them into one contiguous 128-byte span, or scattered the remaining 63 across the buffer in 32 different random arrangements. I measured both versions of the validator on each fixed arrangement, with 15 batches per version.

<figure>
<a href="{{ '/assets/zen5-ascii/placement-light.svg' | relative_url }}">
<picture>
<source media="(prefers-color-scheme: dark)" srcset="{{ '/assets/zen5-ascii/placement-dark.svg' | relative_url }}">
<source media="(prefers-color-scheme: light)" srcset="{{ '/assets/zen5-ascii/placement-light.svg' | relative_url }}">
<img style="width: 100%" src="{{ '/assets/zen5-ascii/placement-light.svg' | relative_url }}" alt="The original validator takes about 338 ns for all three layouts. With ASCII re-entry, uniform spacing takes 248 ns, random placement 198 ns and clustering 51 ns.">
</picture>
</a>
<figcaption>The bars show measured times. The strips reconstruct which checks consumed each part of two random inputs, excluding the initial 64 bytes and final 192 bytes. Select the figure for the full-size SVG.</figcaption>
</figure>

The original validator took about 338 ns in all three cases. With ASCII re-entry, uniform spacing took **247.62 ns** and clustering took **50.96 ns**. Moving the same characters together increased throughput from **132.3 to 643.1 GB/s**, a factor of 4.86. For the 32 random layouts, the per-layout medians ranged from 187.78 to 212.08 ns. Their median was 198.16 ns.

Reconstructing the path through the loop from the recorded byte offsets explains the difference. With uniform spacing, every 512-byte probe encounters another accent. All 63 probes fail. After the initial 64 bytes, the validator performs full UTF-8 checks on 63 groups of 256 bytes. Clustering leaves just one such group and allows 62 successful 512-byte scans. At an effective 5.47 GHz in both cases, the cost fell from 1,355 to 279 cycles per call. Retired instructions fell from 6,263 to 1,170.

The two random inputs in the figure each required full checks on 49 groups. Layout 2 allowed 14 successful 512-byte scans. Layout 20 allowed 21. The latter retired 310 fewer instructions and finished in 190.70 ns instead of 204.05 ns. The lengths of the intervening ASCII runs determined how often the validator could advance by 512 bytes.

When every 256-byte group contains multibyte characters, the validator performs the full UTF-8 checks on every group and never returns to the ASCII loop.

## Recovering L1 bandwidth after a multibyte sequence

The standalone ASCII test checked 32 KiB in 256.42 cycles, within half a cycle of the 256-cycle minimum for loading the input. A UTF-8 validator can use the same reduction over shorter spans. Testing the result every 512 bytes limits the amount of input it has to revisit when it encounters another multibyte character.

On the input with 64 consecutive copies of `é`, the last multibyte sequence ends at byte 147. The original validator continued checking for multibyte sequences all the way to the end of the buffer. The modified validator finished the full checks for that group at byte 319, verified that the next 256 bytes were ASCII and resumed scanning at byte 576. From there, 62 successful iterations of the two-accumulator loop covered **31 KiB of the 32 KiB**.

On that same input, validation fell from **1,832 to 279 cycles**. At 117.5 input bytes per cycle, the complete UTF-8 validator sustained **91.8% of Zen 5’s theoretical L1 load bandwidth**.

[Reproduction instructions and measurement details]({{ '/assets/zen5-ascii/reproduction/' | relative_url }}) · [Standalone experiment]({{ '/assets/zen5-ascii/experiment.zip' | relative_url }}) · [Raw measurements]({{ '/assets/zen5-ascii/measurements.zip' | relative_url }}) · [Source]({{ '/assets/zen5-ascii/scan.c' | relative_url }}) · [Plotting script]({{ '/assets/zen5-ascii/plot.py' | relative_url }})
