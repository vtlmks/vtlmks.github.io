#!/bin/bash
# Copyright (c) 2026 Peter Fors
# SPDX-License-Identifier: MIT

set -euo pipefail
export LC_ALL=C

if (($# < 3)); then
	printf 'usage: %s MK6502 ROM GCC [--cpu N] [--controller N] [--rounds N]\n' "$0" >&2
	exit 1
fi

assets=$(cd -- "$(dirname -- "$0")" && pwd -P)
source_dir=$(realpath -e -- "$1")
image=$(realpath -e -- "$2")
compiler=$(realpath -e -- "$3")
shift 3
compiler_version=$("$compiler" --version)
compiler_version=${compiler_version%%$'\n'*}
image_hash=$(sha256sum < "$image")
image_hash=${image_hash%% *}
if [[ $image_hash != fa12bfc761e6f9057e4cc01a665a7b800ff01ae91f598af1e39a1201d01953fd ]]; then
	printf 'Klaus functional test ROM does not match the study image\n' >&2
	exit 1
fi

work=$(mktemp -d /tmp/al-token-tail.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/source/cputest"
sources=(mknes_cpu.c mknes_cpu_state.h mknes_cpu_bus.inc mknes_cpu_core.inc mknes_cpu_opcodes.c mknes_cpu_opcodes_ud.c cputest/cpuperf.c)
for file in "${sources[@]}"; do
	cp -- "$source_dir/$file" "$work/source/$file"
done
(
	cd "$work/source"
	sha256sum -- "${sources[@]}" > "$work/source.sha256"
	patch --batch --forward --fuzz=0 -p1 < "$assets/tail-jump-probe.patch" >&2
)

cd "$work"
"$compiler" -std=gnu99 -O2 -Wall -Wextra -Werror "$assets/tail-jump.c" -o measure
flags=(-std=gnu99 -O2 -mtune=znver5 -march=x86-64-v2 -falign-functions=32 -falign-loops=32 -finline-limit=800 -fno-plt -mbmi -mbmi2 -fno-argument-alias -fwrapv -fno-stack-protector -fno-PIE -no-pie -fcf-protection=none -ffunction-sections -fdata-sections -fno-non-call-exceptions -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-crossjumping -fno-tree-tail-merge -fno-partial-inlining -Wall -Wextra -Werror -Wstrict-aliasing=3 -Wstrict-overflow=5 -Wno-unused-parameter -Wno-sign-compare -Wno-maybe-uninitialized -Wno-unused-variable -Wno-unused-function -DENABLE_DECIMAL_MODE)

"$compiler" "${flags[@]}" -DCPUPERF_DIAGNOSTIC source/cputest/cpuperf.c -o diagnostic -Wl,--gc-sections
./measure --cases > cases
while read -r width depth; do
	binary=tail-$width-$depth
	"$compiler" "${flags[@]}" -include "$assets/tail-jump-probe.h" "-DTAIL_LEAS=$width" "-DTAIL_DEPTH=$depth" source/cputest/cpuperf.c -o "$binary" -Wl,--gc-sections

	if ((width)); then
		objcopy --only-section=.text -O binary "$binary" "$binary.text"
		objdump -h "$binary" | awk '$2 == ".text" { print $4 }' > "$binary.vma"
	fi
done < cases

perf --version > perf-version
./measure "$image" "$image_hash" "$compiler_version" "$@" > capture.json
cat capture.json
