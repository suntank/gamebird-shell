# Building a Game Bird release candidate

Use a private scratch directory on a sparse-capable Linux filesystem. The guest installer runs the ARM package scripts in an offline VM. It does not run the target OS on the build host. Do not write any of the intermediate images to a device.

The reference build used Pi Zero 2 W, Raspbian Trixie armhf, Pi kernel 6.12.47, and the GamePi13 overlay, panel firmware and controls already matched on the handheld. The expected layout is a DOS table with disk ID 93a62def, a 512 MiB boot volume, 10 GiB protected system, and GAMEBIRD-DATA from sector 22036480. See `assemble.py` and `scripts/gamebird-grow-data.py` for the exact geometry. Check the base UID/GID for the player (1000) and systemd-timesync (991) before building.

## Private inputs

Prepare these in a fresh directory, referred to below as `$work`. Use only trusted sources. Inventory a different reference volume before adapting the filters. The release checker covers known locations and cannot establish that an arbitrary operating system is clean.

* Place the archived **system partition only** at `base-root.ext4`. The old data partition is never an input. Extract its matching boot files to `firmware/`. Never distribute either input.
* Prepare a native or cross-compiled ARMhf shell build with its current base commit embedded. `$arm` must contain gbshell, gblaunch, gblibd, gbhud and gbsplash. This build includes local changes. Record and compare binary hashes.
* Stage the three official releases with the native Nest installer in an isolated profile. Store just `apps/` and `data/nest/` in `nest/image/`. Use the deployed path `/home/gamebird/gamebird-shell` for launcher and registration paths. Verify installed files against the trusted `nest/image.sha256` receipt. Do not include preferences, saves, previous installations or test accounts.
* `emulator-payload/` contains the complete licenses, source and core tree for the data volume. Verify `emulator-payload.sha256`. Follow the [emulator records](../../docs/third-party/kit-emulators.md). Include the rebuilt bsnes .deb in `packages/bsnes-final/` and its matching digest in the protected core receipt. Do not substitute an original bsnes source archive with boot firmware inside.
* Prepare repository-authenticated ARMhf updates under `packages/{updates,security}/`, checksum manifests `SHA256SUMS` and `security-SHA256SUMS`, and tab-separated package, old version and new version files `upgrades.tsv` and `security-versions.tsv`. Verify the complete transaction against the base package status first. Only packages that the authenticated manifests cover may be staged.
* The build VM uses a generic ARM64 kernel in `virt/Image` with ARM32 compatibility, ext4 and virtio block built in. The reference used the uncompressed Ubuntu 24.04 arm64 6.8.0-31-generic kernel and static ARM64 BusyBox at `virt/init/bin/busybox`. Create `virt/init/{proc,dev,sys,base,mod}` as empty directories. This kernel never enters the shipping image. The separate Pi boot test uses the kernel and initramfs extracted from the shipping image.

## Assembly

Run from the repository root with QEMU, e2fsprogs, rsync, cpio, dosfstools, mtools, sfdisk, zstd, ffmpeg and xz available. The workspace-local runtime in `tools/gamebird-vm/runtime.sh` can supply QEMU and mtools. Start with no preexisting destination volumes or output image. Store all build logs outside the release image.

```sh
set -eu
umask 022
python3 scripts/prepare-kit-initramfs.py "$work/firmware" "$arm/gbsplash" "$work/initwork"
python3 tools/kit/stage.py "$work" boot
python3 tools/kit/stage.py "$work" protected --arm "$arm"
python3 tools/kit/stage.py "$work" writable
tools/kit/make-volumes.sh "$work"
tools/kit/prepare-updates.sh "$work"
test ! -e "$work/root.ext4"
mkfs.ext4 -q -b4096 -F -m1 -L rootfs -U a76206bf-fc14-4209-834e-7fc7275f6735 "$work/root.ext4" 2621440
tools/kit/run-builder.sh "$work" copy >"$work/copy.log" 2>&1
grep -q '^COPY-COMPLETE' "$work/copy.log"
tools/kit/run-builder.sh "$work" provision >"$work/provision.log" 2>&1
grep -q '^PROVISION-COMPLETE' "$work/provision.log"
python3 tools/kit/finalize-root.py "$work"
python3 tools/kit/assemble.py "$work" "$out"
python3 tools/check-kit-image.py "$out" --scratch "$work" --nest-checksums "$work/nest/image.sha256"
tools/kit/compress.sh "$out"
GAMEBIRD_VM_DIR="$work/test" tools/kit/smoke-vm.sh "$out"
```

The reference release accelerated the copy phase by running the same filtered rsync in a private mount namespace with read-only source and a fresh destination. The final revision repeated only the protected-file install with the wireless region fix, retaining the already verified package installation.

Keep the boot tests on disposable overlays. They generate a card identity, fill out the data filesystem and exercise services. The second boot tests the SSH login and a Samba file round trip against loopback, using temporary credentials in the guest. On a slow machine set `GAMEBIRD_SMOKE_TIMEOUT=1050`. Repeat with a separate overlay to verify unique identities. Capture component checksums, versions, license review and the physical tests in the [release checklist](../../docs/kit-release.md).

## RC4 factory games

Start with the verified RC3 factory Nest tree and its `nest-files.sha256`.
Use the publisher's local Game Bird ZIPs for Drop Grid and Hungry Hatchling
and the full Plastic Platoon demo ZIP. The following command checks the
four input digests and creates a fresh staging tree for `stage.py writable`.

```sh
python3 tools/kit/prepare-rc4-games.py "$rc3_tree" "$rc3_release/nest-files.sha256" "$work/nest" \
    --drop-grid "$drop_grid_zip" --hatchling "$hatchling_zip" --platoon "$full_platoon_zip"
```

The two Python builds support the handheld's button-only D-pad. Hungry
Hatchling uses audio-only Vorbis tracks. Plastic Platoon keeps the compact
maps and textures with the full edition's soldier portrait and 48 kHz stereo
tracks. Keep `image.sha256` as the kit's new `nest-files.sha256`. The Nest
catalog still describes the published downloads. Reinstalling those releases
can replace the factory fixes until the store packages are updated.

Build both `gbshell` and `gblibd`. The startup scan now pairs launchers with
their local covers. Check those links in the virtual boot log. On hardware,
try the D-pad and action buttons in all three games and listen to the menu
music in Hungry Hatchling and Plastic Platoon. Drop Grid uses sound effects.

## Cartridge core build

Use the exact revisions in [the core record](../../docs/third-party/cartridge-cores.md).
Check out mGBA, ClownMDEmu-libretro and QuickNES_Core as `mgba`, `clown` and
`quicknes` in an external directory. Initialize ClownMDEmu's submodules
recursively. The archive script checks these pins, excludes non-build media,
and creates both a source directory and a .tar.xz before compiling.
Use a clean copy of the original emulator payload at `$work/emulator-payload`.
Before staging the writable partition run

```sh
tools/kit/cartridge-sources.sh "$checkouts" "$base/cartridge-cores"
(cd "$base/cartridge-cores" && bash build-cartridge-cores.sh)
tools/kit/stage-cartridge-cores.sh "$base" "$work"
```

To run the synthetic frame and save tests, set `qemu` to qemu-arm-static and
use the following from the repository root with the same cross compiler.

```sh
src="$base/cartridge-cores"
for spec in mgba:gb mgba:gbc mgba:gba quicknes:nes clownmdemu:md; do
    arm-linux-gnueabihf-gcc -O2 -I "$src/clown/libretro-common/include" \
        tools/kit/test-cartridge-cores.c "$src/cores/${spec%:*}_libretro.so" -lm -o "$base/test-core"
    "$qemu" -E LD_LIBRARY_PATH="$src/cores" -L /usr/arm-linux-gnueabihf "$base/test-core" "${spec#*:}"
done
```

To generate the RC1 offline upgrade use `python3 tools/kit/package-cartridge-update.py
"$work/staging" "$rc1_release" "$work/GameBird-RC1-to-RC2"`. Copy
`tools/kit/RC1-update.md` into its root as README.md and archive that directory.
This delta assumes the RC1 OS baseline. Review the manifest and test it
against a disposable copy of that release before distribution.
