#!/usr/bin/env bash
set -euo pipefail
umask 077

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
if [[ $# -ne 1 ]]; then
  printf 'Usage: %s /path/to/gamebird-sd.img\n' "$0" >&2
  exit 2
fi
source_image=$(realpath -e -- "$1")
if [[ ! -f "$source_image" ]]; then
  echo 'Provide a raw SD-card image file.' >&2
  exit 2
fi
vm_dir=${GAMEBIRD_VM_DIR:-"$script_dir/../../build/gamebird-vm"}
mkdir -p -- "$vm_dir"
vm_dir=$(realpath -- "$vm_dir")
source "$script_dir/runtime.sh"

if [[ -e "$vm_dir/machine" ]]; then
  echo 'A machine already exists here. Set GAMEBIRD_VM_DIR to a new directory to import another card.' >&2
  exit 1
fi
staging=$(mktemp -d "$vm_dir/.machine.XXXXXX")
trap 'rm -r -- "$staging"' EXIT

# Locate the FAT boot partition without mounting or altering the SD image.
boot_offset=$(sfdisk --json "$source_image" | python3 -c '
import json
import sys

table = json.load(sys.stdin)["partitiontable"]
partition = table["partitions"][0]
print(partition["start"] * table["sectorsize"])
')
mcopy -i "$source_image@@$boot_offset" ::kernel8.img ::initramfs8 \
  ::bcm2710-rpi-zero-2-w.dtb ::cmdline.txt "$staging/"
if gzip -t "$staging/kernel8.img" 2>/dev/null; then
  gzip -dc "$staging/kernel8.img" > "$staging/Image"
else
  mv "$staging/kernel8.img" "$staging/Image"
fi
rm -f -- "$staging/kernel8.img"

# Keep the Zero 2 W tree and adapt the devices QEMU exposes on its Pi board.
dtb="$staging/bcm2710-rpi-zero-2-w.dtb"
# Direct kernel boot bypasses the Pi firmware that normally adds this ID.
# Supply the Zero 2 W board revision so rpi-eeprom-update can identify the
# emulated model and skip the Pi 4/5 EEPROM path just as on a handheld.
fdtput -p -t x "$dtb" /system linux,revision 902120
fdtput -t s "$dtb" /aliases serial0 /soc/serial@7e201000
fdtput -t s "$dtb" /aliases serial1 /soc/serial@7e215040
fdtput -t s "$dtb" /soc/serial@7e201000/bluetooth status disabled
fdtput -d "$dtb" /soc/serial@7e201000 skip-init
fdtput -t s "$dtb" /soc/serial@7e215040 status disabled
fdtput -t s "$dtb" /soc/usb@7e980000 compatible brcm,bcm2835-usb
fdtput -t s "$dtb" /soc/usb@7e980000 dr_mode host
fdtput -t s "$dtb" /soc/mmcnr@7e300000 status disabled
# Leave the watchdog registers available and omit the unimplemented ASB block.
fdtput -t s "$dtb" /soc/watchdog@7e100000 compatible brcm,bcm2835-pm-wdt
fdtput -t x "$dtb" /soc/watchdog@7e100000 reg 7e100000 114
fdtput -t s "$dtb" /soc/watchdog@7e100000 reg-names pm
fdtput -t s "$dtb" /soc/mailbox@7e00b840 status disabled

# Apply the framebuffer alias to the guest's RAM overlay on each boot.
TMPDIR="$staging" unmkinitramfs "$staging/initramfs8" "$staging/unpacked"
guest_hook=scripts/init-bottom/gamebird-vm
guest_order=scripts/init-bottom/ORDER
order_path=$(find "$staging/unpacked" -path "*/$guest_order" -print -quit)
test -n "$order_path"
install -Dm755 "$script_dir/guest-init-bottom.sh" "$staging/additions/$guest_hook"
sed '/^\/scripts\/init-bottom\/udev /i /scripts/init-bottom/gamebird-vm "$@"' \
  "$order_path" > "$staging/additions/$guest_order"
(
  cd "$staging/additions"
  printf '%s\n' "$guest_hook" "$guest_order" | cpio --quiet -o -H newc | gzip -n
) >> "$staging/initramfs8"
rm -r -- "$staging/unpacked" "$staging/additions"

# QEMU's SD controller requires a power-of-two capacity. Resize only the overlay.
image_size=$(stat -c %s -- "$source_image")
card_capacity=1
while (( card_capacity < image_size )); do
  card_capacity=$((card_capacity * 2))
done
qemu-img create -q -f qcow2 -F raw -b "$source_image" "$staging/sd.qcow2"
qemu-img resize -q "$staging/sd.qcow2" "$card_capacity"

mv -T -- "$staging" "$vm_dir/machine"
trap - EXIT
printf 'Prepared GameBird VM at %s/machine\n' "$vm_dir"
