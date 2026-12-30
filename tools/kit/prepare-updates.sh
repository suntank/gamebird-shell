#!/bin/bash
# Only use OS packages already authenticated against signed repository indexes.
set -euo pipefail
cd "${1:?provide a private build directory}"
[[ ! -e payload.ext4 && -d staging/protected/root && -d staging/writable ]]
(cd packages && sha256sum -c --quiet SHA256SUMS security-SHA256SUMS)
cp -al packages/{updates,security} staging/protected/
mkdir staging/protected/custom
cp packages/bsnes-final/*.deb staging/protected/custom/
cp staging/writable/gamebird-shell/licenses/protected-cores.sha256 staging/protected/
cat packages/{upgrades,security-versions}.tsv > staging/protected/upgrades.tsv
mkfs.ext4 -q -b4096 -d staging/protected -F -L PAYLOAD payload.ext4 131072
