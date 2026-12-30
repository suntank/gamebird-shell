#!/bin/bash
# Create brand-new boot and persistent storage files. No SD card is accessed.
set -euo pipefail
umask 077
script_dir=$PWD/tools/gamebird-vm
source "$script_dir/runtime.sh"
cd "${1:?provide a private build directory}"
[[ ! -e boot.fat && ! -e data.ext4 && -d staging/boot && -d staging/writable ]]
[[ $(id -u) = 1000 && $(id -g) = 1000 ]] || { echo "Expected UID and GID 1000 for the game library"; exit 1; }
mkfs.fat -C -F32 -n bootfs -h 16384 boot.fat 524288
mcopy -i boot.fat -s staging/boot/* ::
fsck.fat -n boot.fat
for file in kernel8.img initramfs8 cmdline.txt config.txt overlays/gamebird-controls.dtbo overlays/audremap18.dtbo; do
    mtype -i boot.fat "::/$file" | cmp "staging/boot/$file" -
done
(cd staging/writable; sha256sum -c --quiet ../../emulator-payload.sha256)
(cd staging/writable/gamebird-shell; sha256sum -c --quiet ../../../nest/image.sha256)
mkfs.ext4 -q -F -b4096 -m1 -E root_owner=0:0,lazy_itable_init=0,lazy_journal_init=0 \
    -U c4cec087-bbc2-4864-9c06-52f4dd17c0a9 -L GAMEBIRD-DATA -d staging/writable data.ext4 915456
# The game owner can write games and saves but not system state. 991 is
# systemd-timesync on the matched base. Leave all owner setup progress absent.
{
    for name in /system /system/{network-connections,alsa,bluetooth,rfkill,timesync,timesync/clock}; do
        uid=0
        if [[ $name == /system/timesync* ]]; then uid=991; fi
        echo "sif $name uid $uid"
        echo "sif $name gid $uid"
    done
    echo 'sif / mode 040755'
} | debugfs -w -f - data.ext4
e2fsck -fn data.ext4
