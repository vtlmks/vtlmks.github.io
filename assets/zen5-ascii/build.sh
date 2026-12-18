#!/bin/bash
# Copyright (c) 2026 Peter Fors
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "$0")"
printf '%s\n' '220644de516187841b218779f3f626fbec234081d563e7499e4dcd813b566b7c  utf8_utf16le.h' | sha256sum -c
"${CC:-clang}" -std=c99 -O2 -Wall -Wextra -Werror -fPIE -pie scan.c -o "${OUTPUT:-scan}"
"${CC:-clang}" -std=c99 -O2 -Wall -Wextra -Werror -fPIE -pie -DFIXED scan.c -o "${OUTPUT:-scan}-fixed"
"${CC:-clang}" -std=c99 -O2 -Wall -Wextra -Werror -fPIE -pie -DASCII_SWEEP scan.c -o "${OUTPUT:-scan}-ascii"
"${CC:-clang}" -std=c99 -O2 -Wall -Wextra -Werror -fPIE -pie -DPLACEMENT scan.c -o "${OUTPUT:-scan}-layout"
{
	patch --silent --output=- utf8_utf16le.h < reentry.patch
	cat scan.c
} | "${CC:-clang}" -std=c99 -O2 -Wall -Wextra -Werror -fPIE -pie -DPLACEMENT -D_GNU_SOURCE= -DFFUTF_IMPLEMENTATION= -x c - -o "${OUTPUT:-scan}-reentry"
