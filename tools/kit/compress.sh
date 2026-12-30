#!/bin/bash
# Verify both the raw readback and the decompressed stream against the build.
set -euo pipefail
cd "$(dirname "$1")"
raw=$(basename "$1")
[[ -f $raw && $raw == *.img && -f $raw.sha256 && ! -e $raw.xz ]]
expected=$(awk 'NR==1 {print $1}' "$raw.sha256")
[[ $expected =~ ^[a-f0-9]{64}$ ]]
xz -T3 -1 --check=crc64 --keep "$raw"
sha256sum "$raw.xz" >"$raw.xz.sha256"
sha256sum -c "$raw.xz.sha256"
readback=$(xz -dc -T3 "$raw.xz" | sha256sum)
[[ ${readback%% *} == "$expected" ]] || { echo "Uncompressed checksum mismatch"; exit 1; }
xz --list "$raw.xz"
echo "Verified decompression to $expected"
