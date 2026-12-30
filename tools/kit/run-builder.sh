#!/bin/bash
# Build in an offline ARM virtual machine; no privilege or physical disks.
set -euo pipefail
script_dir=$PWD/tools/gamebird-vm
source "$script_dir/runtime.sh"
work=$(realpath "$1")
case "$2" in copy|provision) ;; *) exit 2;; esac
for file in "$work"/{root,base-root}.ext4; do
    [[ -f $file && ! -L $file && $(stat -c %s "$file") = 10737418240 ]]
done
install -m755 tools/kit/build-init "$work/virt/init/init"
cp tools/kit/{copy-os,provision,install}.sh "$work/virt/init/"
cd "$work"
(cd virt/init; find . -print0 | cpio --null -o --quiet -H newc --owner=0:0 > ../init.cpio)
payload=()
if [[ $2 == provision ]]; then
    [[ -f payload.ext4 && ! -L payload.ext4 ]]
    payload=(-drive file=payload.ext4,if=none,id=payload,readonly=on,format=raw -device virtio-blk-pci,drive=payload,addr=0x4)
fi
exec qemu-system-aarch64 "${qemu_data[@]}" -machine virt,gic-version=3 -cpu cortex-a72 -smp 3 -m 1536 -nodefaults -display none -nic none -monitor none -serial stdio -no-reboot \
    -kernel virt/Image -initrd virt/init.cpio -append "console=ttyAMA0 quiet panic=2 gamebird.$2=1" \
    -drive file=base-root.ext4,if=none,id=base,readonly=on,format=raw -device virtio-blk-pci,drive=base,addr=0x2 \
    -drive file=root.ext4,if=none,id=target,format=raw,cache=writeback,discard=unmap -device virtio-blk-pci,drive=target,addr=0x3 "${payload[@]}"
