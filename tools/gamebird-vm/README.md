# GameBird virtual machine

Run this from the repository root to open the handheld display.

```sh
./tools/gamebird-vm/run.sh
```

Use the arrow keys for the D-pad, **D** for A, **S** for B, and **Enter** for
Start. Use **Shift** for Select with the X11 display profile and **Backspace**
with the framebuffer-only profile. Each game uses its own keyboard controls.
The terminal running QEMU shows the serial login
from the imported image. Allow a few minutes for a cold boot. Use `--headless`
for a serial-only session or `--network` to connect the emulated USB Ethernet
adapter through QEMU's user-mode network. The default launch is offline.

The VM uses QEMU's Raspberry Pi 3A+ board model with four Cortex-A53 cores,
512 MiB of RAM, and an emulated SD card. It boots the GameBird image's kernel,
initramfs, and a Zero 2 W device tree adapted for QEMU. The display-enabled
profile uses a 480×480 framebuffer and software X11 rendering for the shell
and games. Fresh imports default to a 240×240 framebuffer. The guest sees a
virtual USB keyboard, mouse, and audio device. VideoCore 3D, the SPI panel controller, GPIO buttons,
battery sensing, and the handheld's wireless and onboard audio hardware
require the physical device for hardware testing.

The September backup booted the launcher and displayed its game library and
Start menu. A SNES launch using the archived RetroArch setup produced a blank
screen in the VM.

## Import another GameBird card

Install `qemu-system-arm`, `qemu-system-gui`, `qemu-utils`, `mtools`,
`device-tree-compiler`, `initramfs-tools-core`, `cpio`, and `python3` if
the workspace QEMU runtime is unavailable.

Start with a raw GameBird SD-card image. For a Zstandard-compressed backup,
check its published or saved SHA-256 if available and unpack it with
`zstd -d --sparse`. The image must include the firmware partition and the
matching `kernel8.img`, `initramfs8`, and Zero 2 W device tree.

```sh
GAMEBIRD_VM_DIR="$PWD/build/gamebird-vm-new" \
  ./tools/gamebird-vm/prepare.sh /path/to/gamebird-sd.img
GAMEBIRD_VM_DIR="$PWD/build/gamebird-vm-new" \
  ./tools/gamebird-vm/run.sh
```

Keep the source image at its original path. The VM's qcow2 disk references
it as a read-only base and stores guest writes in the qcow2 file. A fresh
import has its own qcow2 disk. The guest keeps the card's root and data
partitions, including the GameBird library and RetroArch configuration.
