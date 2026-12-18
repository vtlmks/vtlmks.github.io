#!/bin/bash
# Copyright (c) 2026 Peter Fors
# SPDX-License-Identifier: MIT

set -euo pipefail
cd "$(dirname "$0")"
layout=${1:-original}
case "$layout" in
	original) flags=() ;;
	trainer) flags=(-DTRAINER) ;;
	blocks) flags=(-DTRAINER -DBLOCKS) ;;
	scale) flags=(-DTRAINER -DBLOCKS -DSCALE) ;;
	spacing) flags=(-DTRAINER -DBLOCKS -DSPACING) ;;
	observe) flags=(-DOBSERVE) ;;
	register) flags=(-DREGISTER) ;;
	constant) flags=(-DCONSTANT) ;;
	first) flags=(-DFIRST) ;;
	second) flags=(-DSECOND) ;;
	*) exit 1 ;;
esac
out=${BUILD_DIR:-build}/$layout
mkdir -p "$out"
"${CC:-gcc}" -nostdlib -shared -fPIC "${flags[@]}" split.S -o "$out/libloops.so"
readelf -SW "$out/libloops.so" | grep -Eq '\.text +PROGBITS +0*1000 +0*1000 +0*2000 '
nm -D "$out/libloops.so" | grep -Eq '^0*2100 T workload$'
cp --reflink=never "$out/libloops.so" "$out/libcopy.so"
cmp "$out/libloops.so" "$out/libcopy.so"
if [[ $layout == trainer || $layout == blocks || $layout == scale || $layout == spacing ]]; then
	for spec in S16-16-16 S24-24-16 S30-30-16 S31-31-16 S32-32-16 S33-33-16 S34-34-16 S40-40-16 S48-48-16 WIDE-32-32 READONLY-16-0; do
		IFS=- read -r variant stride width <<< "$spec"
		"${CC:-gcc}" -nostdlib -shared -fPIC "-DSTEP=$stride" "-DWIDTH=$width" split.S -o "$out/$variant.so"
		readelf -SW "$out/$variant.so" | grep -Eq '\.text +PROGBITS +0*1000 +0*1000 +0*2000 '
		cmp -i 4096 -n 4096 "$out/libloops.so" "$out/$variant.so"
	done
fi
"${CC:-gcc}" -std=c99 -O2 -Wall -Wextra -Werror -fno-pie -no-pie -DREDUCE -DASSEMBLY "${flags[@]}" repro.c -L"$out" '-Wl,-rpath,$ORIGIN' -lloops -ldl -o "$out/split"
