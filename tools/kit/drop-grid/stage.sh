#!/usr/bin/env bash
# Rebuild only the bundled copy of Drop Grid. The Nest package stays intact.
set -euo pipefail
[[ $# == 2 ]] || { echo "Usage: $0 RC4_GAME EMPTY_OUTPUT" >&2; exit 2; }
tools=$(realpath "$(dirname "$0")")
source_dir=$(realpath "$1")
mkdir -p "$2"
out=$(realpath "$2")
[[ -z $(ls -A "$out") ]] || { echo "Use an empty output directory" >&2; exit 1; }
cd "$source_dir"
sha256sum -c "$tools/rc4.sha256"
# Only copy files in the shipping manifest. Exclude local saves and caches.
cut -c 67- "$tools/rc4.sha256" | xargs cp --parents -t "$out" --
cd "$out"
patch --batch -F0 -p1 < "$tools/readability.patch"
echo 'c9602abdfb2edcf9ea1fb494453d5e15f8b699eff90e8425a7ed4bf6fd698636  main.py' | sha256sum -c -
