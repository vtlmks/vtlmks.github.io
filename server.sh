#!/bin/sh
set -eu

CDPATH= cd -- "$(dirname -- "$0")"

if ! command -v bundle >/dev/null 2>&1; then
	PATH="$PWD/.bundle/bin:$PATH"
fi

if ! command -v bundle >/dev/null 2>&1; then
	printf '%s\n' 'Ruby and Bundler are required to run the local preview.' >&2
	exit 1
fi

bundle check >/dev/null 2>&1 || bundle install
exec bundle exec jekyll serve --host 127.0.0.1 "$@"
