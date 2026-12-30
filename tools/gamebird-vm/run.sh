#!/usr/bin/env bash
set -euo pipefail
umask 077

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
vm_dir=${GAMEBIRD_VM_DIR:-"$script_dir/../../build/gamebird-vm"}
vm_dir=$(realpath -m -- "$vm_dir")
source "$script_dir/runtime.sh"
machine="$vm_dir/machine"
if [[ ! -r "$machine/sd.qcow2" ]]; then
  echo 'Prepare a GameBird SD image with prepare.sh first.' >&2
  exit 1
fi

display=gtk,zoom-to-fit=on
network=(-nic none)
while [[ $# -gt 0 ]]; do
  case "$1" in
    --headless) display=none ;;
    --network) network=(-netdev user,id=gamebirdnet -device usb-net,netdev=gamebirdnet) ;;
    --) shift; break ;;
    *) printf 'Unknown argument %s. Put QEMU arguments after --.\n' "$1" >&2; exit 2 ;;
  esac
  shift
done
audio=none
if [[ "$display" != none && -S "${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/pulse/native" ]]; then
  audio=pa
fi
read -r -a original_args < "$machine/cmdline.txt"
boot_args=()
framebuffer_depth=16
framebuffer_width=240
framebuffer_height=240
for arg in "${original_args[@]}"; do
  case "$arg" in
    console=* | fbcon=* | watchdog_disarm=* | cloud-init=* | splash | quiet) ;;
    bcm2708_fb.fbdepth=16 | bcm2708_fb.fbdepth=32) framebuffer_depth=${arg#*=} ;;
    bcm2708_fb.fbwidth=*) framebuffer_width=${arg#*=} ;;
    bcm2708_fb.fbheight=*) framebuffer_height=${arg#*=} ;;
    *) boot_args+=("$arg") ;;
  esac
done
# The VM's X11 display uses XRGB8888. Keep RGB565 for profiles using fbdev only.
framebuffer_pixel_order=1
if [[ "$framebuffer_depth" == 32 ]]; then
  framebuffer_pixel_order=0
fi
boot_args+=(
  console=ttyAMA0,115200 fbcon=map:9 watchdog_disarm=0
  cloud-init=disabled systemd.mask=rpi-resize-swap-file.service
  "bcm2708_fb.fbwidth=$framebuffer_width" "bcm2708_fb.fbheight=$framebuffer_height"
  "bcm2708_fb.fbdepth=$framebuffer_depth"
)
if [[ -n ${GAMEBIRD_VM_KERNEL_ARGS:-} ]]; then
  boot_args+=("$GAMEBIRD_VM_KERNEL_ARGS")
fi

exec qemu-system-aarch64 "${qemu_data[@]}" \
  -name GameBird -machine raspi3ap -smp 4 -m 512M \
  -kernel "$machine/Image" -initrd "$machine/initramfs8" \
  -dtb "$machine/bcm2710-rpi-zero-2-w.dtb" -append "${boot_args[*]}" \
  -drive "if=sd,format=qcow2,file=${machine//,/,,}/sd.qcow2" \
  -global "bcm2835-fb.xres=$framebuffer_width" -global "bcm2835-fb.yres=$framebuffer_height" \
  -global "bcm2835-fb.pixo=$framebuffer_pixel_order" \
  -device usb-kbd -device usb-mouse "${network[@]}" \
  -audiodev "$audio,id=gamebirdaudio" -device usb-audio,audiodev=gamebirdaudio \
  -display "$display" -serial mon:stdio "$@"
