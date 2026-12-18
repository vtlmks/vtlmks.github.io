---
layout: post
title: "A persistent Zen 5 slowdown follows a four-byte load instruction"
date: 2026-12-18 22:00:00 +0100
---

On a Ryzen 9 9950X3D, a streaming loop could more than double the time taken by a subsequent loop over 4 KiB of hot data. The two loops used separate buffers and executed at different virtual addresses. In one arrangement, the streaming loop architecturally executed just one instruction from a page shared with the probe, a four-byte `vmovdqu`. Exchanging that instruction with a four-byte NOP across a page boundary changed which page the loops had to share for the slowdown to appear.

The [original investigation]({{ '/2026/11/29/zen-5-memory-dependency-state/' | relative_url }}) measured two performance regimes in simdutf's AVX2 conversion from UTF-16LE to UTF-8. In the slow regime, some input loads took over 50 cycles from IBS tagging to completion despite hitting L1D. A store drain before each call left the penalty largely intact. A brief entry into C1 cleared it in all 26 verified trials.

## Testing fixed output offsets in simdutf

The Haswell implementation of `convert_utf16le_to_utf8` in [simdutf 9.5.0](https://github.com/simdutf/simdutf/releases/tag/v9.5.0) includes a disabled fast path for blocks in which all 16 UTF-16 code units encode to three UTF-8 bytes each. Its fixed output offsets make it useful for testing whether the slowdown depends on how the converter calculates store addresses.

A source comment points out that wider registers make this specialization less likely to be useful. A single ASCII space in an otherwise three-byte block is enough to rule it out for all 16 code units. With the specialization enabled, mixed blocks that reach the extra test still need the general packing code.

The input was the sequence `日本語` repeated to fill 2,048 UTF-16 code units, producing 6,144 bytes of UTF-8. After excluding surrogates, the general path uses a mask derived from the input to select four table rows. Each row supplies a shuffle and the number of bytes to advance the output pointer. On this input the number is always 12. The address of the next store still depends on the count loaded from the table.

The experimental build enables the three-byte path when the mask is zero. In that case it uses two 256-bit shuffles and stores at offsets 0, 12, 24 and 36. The next block starts 48 bytes farther along. Both the packing instructions and the address calculations change.

Every full vector in this 4 KiB CJK input qualifies for the fast path. On the Ryzen 9 9950X3D with GCC 16.2.0, enabling it reduced the median time before training from **288.9 to 209.1 ns**, a **38.2% increase in throughput**. In the second-mapping test below, the number of placement-specific slowdowns fell from **51 of 60 to zero**. This experiment measures the case most favorable to the specialization. It does not measure the cost of the extra branch on mixed text or the effect on other processors.

A second build tested fixed offsets while retaining the four original table-driven shuffles. When the mask was zero, it used the same fixed store offsets and 48-byte advance as the fast path. GCC 16.2.0 generated all four table lookups for the shuffles. The store addresses no longer depended on the lengths in those rows. GCC placed the first store before the branch. With a zero mask in `eax`, execution jumped directly to the second store. The displacements below are in decimal.

```asm
vmovdqu  [rdx], xmm9
test     eax, eax
je       .Lthree
; variable-length path omitted
.Lthree:
vmovdqu  [rdx+12], xmm1
add      rdx, 48
vmovdqu  [rdx-24], xmm8
vmovdqu  [rdx-12], xmm0
```

### Measuring the effect of the preceding conversion

The simdutf and assembly placement tests use the same procedure between trials. A pair consists of two batches of 8,192 calls. The second batch shifts the output by 128 bytes. Before each baseline the program requests a 2 ms sleep, runs 8,192 warmup calls at the shifted output placement, then measures the original and shifted placements in that order. After the post-training measurements it repeats the sleep and warmup and records a final pair. The next trial starts with its own sleep and warmup.

The sleep gives the core an opportunity to enter an idle state. These tests do not measure C1 residency or require a return to a known fast time. The final pair is a check on recovery and never determines whether a trial is retained. An already slow baseline stays in the data. A placement that starts slow and stays equally slow relative to the other placement will produce no qualifying increase.

Between the baseline and the next two CJK pairs, the trainer converted 640 MiB of UTF-16LE ASCII in separate buffers. A trial qualified if the ratio of original to shifted time increased by at least 10% over its own baseline in both pairs. The two columns show how often this happened when the ASCII conversion used a second mapping of the same library or the probe's own entry point.

| Haswell implementation | Second mapping | Same entry |
| --- | ---: | ---: |
| Stock | **51/60** | **49/60** |
| Three-byte fast path | 0/60 | 0/60 |
| Table shuffles, fixed offsets | 0/60 | 0/60 |
| Load three vectors ahead | 0/60 | 0/60 |

Training through a second mapping produced a slowdown in all ten stock launches. In the 51 qualifying trials, median time at the original placement rose from 288.9 to 337.2 ns per call in the second pair. The shifted median went from 290.1 to 286.0 ns. In the other nine trials the original placement went from 289.1 to 286.7 ns.

Across all 60 second-mapping trials with the three-byte fast path, the median at the original placement was **209.1 ns before and 209.1 ns after training**. Retaining the table shuffles with fixed offsets gave **268.3 and 266.6 ns**. Both changes removed the observed placement-specific penalty. Fixed offsets alone saved about 21 ns before training. The full fast path saved a further 59 ns.

The read-ahead build kept the variable output increments and loaded 96 bytes ahead in the main loop. Its zero count has a different interpretation. In one trial the original placement went from 287.27 to 329.85 ns and the shifted placement from 289.53 to 330.71 ns. Both slowed by about 14%, leaving the ratio almost unchanged. A comparison against a shifted buffer can miss a slowdown common to both placements.

## Separating the load from the rest of the trainer

Recompiling a converter also moves instructions. In the GCC builds the input load moved from offset `0x1d2dc` in the stock library to `0x1d2f0` with fixed offsets and `0x1d2ed` with the full fast path. The source-level comparisons alone cannot separate the effect of a dependency from the effect of instruction placement.

An earlier comparison showed why instruction placement needed a separate test. A second mapping of the same library could trigger the slowdown. A byte-identical copy of the library mapped at the same trainer virtual address failed to do so. In the [placement experiment with simdutf 9.5.0](https://github.com/vtlmks/zen5-memory-dependency-repro/tree/3c8b7d81d453ad53503a86fc4c1a2bd24297642e), the counts were 54 of 60 and 0 of 60 respectively. Copying an entire library changes the backing of every instruction in the loop.

Liu et al. report in [SSBench, Table II and the discussion of AMD processors](https://www.comp.nus.edu.sg/~tcarlson/pdfs/liu2026sacomdpomc.pdf#page=9) that the memory dependence predictor on a Ryzen 9 9950X uses the physical address of the load instruction for indexing. That address identifies the machine code. The address in the source operand identifies the data being read.

If the predictor retains state associated with a load, two mappings of that load can refer to the same predictor entry. The slowdown should be able to transfer between different virtual mappings that share the load, even if the remaining trainer instructions come from a different file. Sharing the remaining instructions alone should be insufficient.

The [assembly reduction]({{ '/assets/zen5-load-ip/split.S' | relative_url }}) places the input load in the last four bytes of a 4 KiB page. The next instruction starts on the following page. These are byte offsets from the beginning of the two-page code region.

```asm
0x0ffc   vmovdqu ymm0, [rsi]
0x1000   vptest  ymm0, ymm2
0x1005   jne     .Lwide
```

The trainer reads repeated `0x4141` words. The test of bit 15 in each word falls through, and the trainer stores the low 16 bytes of each 32-byte input vector. Its entry sequence, test, store, loop branch and return all execute on the second page. The load is the only instruction the trainer architecturally executes on the first page. This describes the path through the program. The experiment does not track speculative instruction fetches or execution.

The probe reads repeated `0x8000` words and takes the branch. Its output path is on the first page, outside the trainer's executed path. The probe's mapping stays fixed for the entire process. For each trial, the [harness]({{ '/assets/zen5-load-ip/reduce.h' | relative_url }}) maps each trainer page independently from the probe's library or a byte-identical copy with a different inode. The trainer always occupies the same virtual addresses within a process. Page sharing here refers to mappings of the same file at the same offset. The experiment does not read physical page numbers.

## Moving the load across the boundary

A test at one fixed offset leaves the identity of the load coupled to the location of the loop branch target. To separate them, two builds exchange the load with a four-byte NOP. The loop branches to offset `0x0ffc` in both builds. A byte comparison of the two 8 KiB code regions found differences only in these eight bytes.

| Offset | Load first | Load second |
| --- | --- | --- |
| `0x0ffc` | `vmovdqu` | `nop` |
| `0x1000` | `nop` | `vmovdqu` |
| `0x1004` | `vptest` | `vptest` |

Each trial measures the probe twice before training. The input starts at page offset `0x240`. The two measurements use output offsets `0x280` and `0x300`, 128 bytes apart in a separate region. Each measurement averages 8,192 calls. After 640 MiB of streaming input, two more pairs measure the same placements. A trial qualifies when the ratio of original to shifted time increases by at least 10% over its own baseline in **both** post-training pairs.

The experiment ran on logical CPU 9 with SMT and boost enabled, using GCC 16.2.0 on Linux 7.3.4. Each layout ran in eight processes with six trials of each mapping per process. Case order reversed on alternate rounds. The counts include every trial in this series, including launches that stayed fast throughout.

| Trainer pages shared with probe | Load first | Load second |
| --- | ---: | ---: |
| Both | 18/48 | 18/48 |
| First only | **16/48** | 0/48 |
| Second only | 0/48 | **17/48** |
| Neither | 0/48 | 0/48 |
| No training | 0/48 | 0/48 |

The result reversed when the load moved. In the first layout, sharing just the page containing the load sufficed in four of eight launches. In the second layout, sharing that same page meant sharing only the NOP on the trainer's architectural path. All 48 trials stayed below the criterion. Sharing the second page instead produced episodes in three of eight launches.

The trials within a process were strongly correlated. For example, the 18 qualifying trials with both pages shared in the second layout came from three launches in which every round qualified. The other five launches produced none.

Among the 16 qualifying first-page-only trials in the first layout, median probe time rose from **111.7 to 274.5 ns** per call in the second post-training batch. The shifted medians were 107.8 and 107.7 ns. The increase was specific to the output placement. The medians describe only the trials that met the two-pair criterion.

## Removing a dependency without changing the addresses

The probe reads 32 bytes per iteration and issues four 16-byte stores, advancing the output pointer by 12 bytes after each store. The stride comes from the input vector.

```asm
vmovd   eax, xmm0
and     eax, 0x1000
or      eax, 12
imul    eax, eax, 1
imul    eax, eax, 1
imul    eax, eax, 1
```

All input words are `0x8000`, so bit 12 is clear. The three multiplies by one deliberately delay the stride. The first store can use the current output pointer. The following stores and the next iteration's starting pointer depend on the result. A delay to a load can therefore delay the addresses of stores that precede subsequent loads.

The mask in `ymm2` also consists of repeated `0x8000` words. Changing `vmovd eax, xmm0` to `vmovd eax, xmm2` supplies exactly the same bits from a register initialized before the loop. The load still supplies the branch test and all four stores' data. Only one byte of the 8 KiB code region changes, from `c0` to `d0` in the register encoding of `vmovd`.

This comparison uses the layout without a NOP, with the input load at `0x0ffc`. A second control replaces the five-byte `and` with a five-byte `mov eax, 0`, breaking the dependency one instruction later.

| Source of stride | Both pages shared | First only |
| --- | ---: | ---: |
| Loaded vector | 11/48 | 13/48 |
| Preloaded mask | 0/48 | 0/48 |
| Immediate zero before the OR | 0/48 | 0/48 |

All three builds produced zero qualifying trials with the second page alone, with both pages copied, or with training omitted. The register control preserves the input and output addresses, the stored bytes and the instruction offsets. The builds use separate executable files and fresh processes. This tests whether the slowdown is observable with each dependency chain. It does not establish whether the trainer created the same internal state in every build.

## Equal strides inside the training loop

The trainer loads 32 bytes and stores 16. Changing the distance between successive stores from 31 to 32 to 33 bytes produced **20, 0 and 18** qualifying trials out of 48 per case. At 32 bytes the distance between the input and output pointers stays constant throughout a 4 MiB pass. At 31 or 33 bytes it changes by one byte per iteration. Those changes also affect store alignment.

To separate the two effects, the next comparison divides each pass into 4 KiB calls. Each call processes 128 vectors. With a 33-byte output stride, the next output block starts 4,224 bytes after the current one. The trainer can reach exactly the same block starts by advancing both pointers by 32 bytes per iteration and adding 128 bytes to the output pointer at the boundary. In the latter case every store is 32-byte aligned. The corresponding change for a 31-byte stride is to move the next block back by 128 bytes, reusing part of the previous output region.

| Store stride | Output block spacing | Qualifying trials |
| ---: | ---: | ---: |
| 31 B | 3,968 B | 18/48 |
| 32 B | 3,968 B | 17/48 |
| 32 B | 4,096 B | 1/48 |
| 32 B | 4,224 B | 20/48 |
| 33 B | 4,224 B | 20/48 |

The three rows with a 32-byte stride execute the same trainer instructions. In the 20 qualifying trials with 4,224-byte spacing, the median original probe time rose from 110.5 to 267.5 ns per call in the second pair. The shifted median went from 107.3 to 106.6 ns. The effect survives both equal strides inside the loop and aligned stores.

The block boundaries also mattered when both pointers advanced continuously. In two further series of eight launches each, contiguous 4 KiB calls produced 7/48 and 12/48 qualifying trials. A single 4 MiB call with equal strides produced 0/48 in each of the three series. Splitting a pass changes the frequency of loop exits, returns and address calculations even when the sequence of data addresses is identical.

In the last series, increasing the block size from 4 to 16 KiB while scaling the extra output advance from 128 to 512 bytes kept the average advance at 33 bytes per vector. The count fell from 15/48 to 0/48. With the corresponding negative adjustments it fell from 17/48 to 0/48. Contiguous 16 KiB calls still produced 8/48 in the same processes. The mean advance alone cannot explain the result. This comparison changes the size and frequency of the adjustment together.

The shifted probe can itself slow down. In the seventh launch of the first series, the first trial with contiguous 4 KiB calls went from 110.10 to 268.20 ns at the original placement. In the next trial that placement stayed near 107 ns, while the shifted time rose from 107.73 to 137.22 ns. The second pair then gave a relative change of **−21.36%**. Only the first trial qualified. A zero count means the original placement never met the two-pair criterion relative to the shifted placement.

## A fast first pair can miss an episode

The two-pair test asks whether the effect is visible immediately. To check for later transitions, a separate run kept probing for one second after training, with the original layout and all five mapping cases. An episode starts at the first of two consecutive qualifying pairs and ends when the ratio falls below the threshold.

| Trainer pages shared | Trials with an episode |
| --- | ---: |
| Both | 6/22 |
| First only, containing the load | 10/23 |
| Second only | 0/23 |
| Neither | 0/23 |
| No training | 0/22 |

Four processes ran six rounds each. Seven of the 120 trials recorded at least one thread context switch between the end of the baseline and the end of the observation window and were excluded.

In one first-page-only trial, the first qualifying pair started **602.1 ms after training ended**. The episode lasted another 398.6 ms through the end of the observation window. In another trial with the same placement, the first pair qualified and the episode continued for the entire second. Some runs repeatedly crossed the threshold. In one launch, five of the six trials sharing both pages accounted for 327 separate episodes. A threshold crossing within this sequence cannot identify when a hardware structure changed state.

The earlier [single-page assembly reduction](https://github.com/vtlmks/zen5-memory-dependency-repro/blob/3c8b7d81d453ad53503a86fc4c1a2bd24297642e/README.md#placement-results-on-zen-5) stayed above threshold for 2,374 consecutive pairs over 5,001 ms in one continuous run. Each pair made 16,384 calls with 128 executions of the common vector load per call. That is approximately 4.98 billion executions of the load while the measured effect persisted. Both the original and shifted calls contribute to this count.

## Recognizing the pattern in C and C++

In a variable-length encoder, look at the arithmetic that determines **where the next store goes**. The following C pseudocode represents the inner loop after validation. Each input block contains 16 code units. The packer writes the encoded bytes and returns their count.

```c
while(remaining >= 16) {
	vector = load16(input);
	output += pack(vector, output);
	input += 16;
	remaining -= 16;
}
```

The next input address is available independently. The next output address depends on the loaded vector through the count returned by `pack`. If a later load waits for that store address, the count calculation can become part of a dependency chain across iterations. The same pattern occurs in a filter that advances its output by the number of selected elements.

When a common case has a known width, the program can express that width directly. Here the block has already passed the surrogate check, so 16 code units of at least `0x800` encode to exactly 48 bytes.

```c
if(all_three_byte(vector)) {
	store_triplets(output, vector);
	output += 48;
} else {
	output += pack(vector, output);
}
```

The store data and the branch still depend on the input. On the predicted three-byte path the processor can calculate the next output address before the packed bytes are ready. The fixed-offset simdutf build tests this change while retaining the table shuffles. For mixed-width blocks the general path still needs the actual count.

In C, `restrict` can tell the compiler that the input and output buffers are disjoint. The processor still has to decide whether to issue a load while an older store address remains unresolved. The hand-written assembly loop exhibits the delay with disjoint buffers.

To test a candidate loop, compare the same input and addresses before and after the preceding workload. Check both absolute times as well as their ratio, repeat with fresh processes and keep the first measurements after training. A 128-byte output shift preserves cache line alignment. In the original measurements that shift kept the CJK conversion fast, yet the Latin conversion slowed from 991 to 1,702 cycles per call at the shifted placement. A benchmark that sleeps before every timed batch can miss a state that clears during idle.

Inspect the generated code to see whether the next store address still depends on a value loaded from the input or from a table indexed by it. The [standalone AVX2 diagnostic](https://github.com/vtlmks/zen5-memory-dependency-repro/tree/a0fef1569562f12f9e25e46ec8c6fef62ed15f1e#offline-cpu-diagnostic) checks for the timing pattern on a machine without downloading simdutf. From the repository directory, choose an available logical CPU and run the following commands.

```sh
./build.sh reduce
taskset -c 9 ./diagnose.py
```

The diagnostic reports the two placements separately and checks three negative controls across ten launches. A positive result establishes that the machine can exhibit this behavior in the test loop. Establishing that an application is affected requires testing its own loop.

## Comparing the fast path with FFUTF

FFUTF's AVX2 converter also has a fixed 48-byte output advance for 16 three-byte characters. A separate benchmark compared the two converters on the same 4 KiB input without the preceding ASCII workload. The table gives median nanoseconds per call over three runs of 131,072 calls each. The matrix calls FFUTF's AVX2 kernel directly and simdutf through its C entry point with only the Haswell backend enabled. The simdutf column uses the re-enabled fast path throughout.

| Compiler for FFUTF / simdutf | FFUTF | simdutf |
| --- | ---: | ---: |
| GCC / GCC | 239.90 | **209.84** |
| Clang / GCC | **190.71** | 209.55 |
| Clang / Clang | 192.67 | 192.21 |

With GCC 16.2.0 building both, simdutf processed 14.3% more input per second. Switching the FFUTF benchmark build to Clang 23.1.8 put FFUTF ahead by 9.9% against the byte-identical simdutf library. With Clang building both, the median times differed by 0.46 ns, less than the run-to-run spread of either converter. The [builds and individual timings]({{ '/assets/zen5-load-ip/reproduction/#comparing-ffutf-and-simdutf' | relative_url }}) show why the compiler pairing matters even for two implementations written with AVX2 intrinsics.

## What follows the load instruction

The page exchange separates the input load from the loop branch target and the trainer's store. When the NOP moved to the first page, sharing the branch target on that page ceased to predict where the penalty appeared. The result follows the backing of the load instruction, in agreement with the physical instruction address indexing reported by SSBench.

A [memory dependence predictor](https://www.comp.nus.edu.sg/~tcarlson/pdfs/liu2026sacomdpomc.pdf#page=2) can hold a younger load until an older store's address is available. In this loop the input address advances independently by 32 bytes, while the output pointer depends on a previous input load. If a younger load has to wait for that pointer, the wait can extend the dependency chain across iterations. The register substitution removes that route for a delay to propagate without changing a single data address.

The trainer and probe each use disjoint input and output buffers. There is no actual store-to-load dependency between those streams. Equal input and output strides during training still allow the slowdown to appear when the same stream is processed in short calls. The event that creates the persistent state remains unresolved.

For the CJK conversion, the relevant distinction is between a length that happens to equal 12 on every iteration and a store address the processor can calculate without waiting for that length. The fixed-offset build kept the table shuffles and lost the placement-specific penalty. The separate question of whether to enable the full fast path by default depends on how often entire vectors qualify and what the extra test costs when they do not.

[Reproduction instructions and results by launch]({{ '/assets/zen5-load-ip/reproduction/' | relative_url }}) · [Assembly experiment]({{ '/assets/zen5-load-ip/experiment.zip' | relative_url }}) · [simdutf comparison]({{ '/assets/zen5-load-ip/conversion.zip' | relative_url }})
