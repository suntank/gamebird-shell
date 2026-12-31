#!/bin/bash
# Boot a trusted raw release image twice, offline. Only the fresh VM directory
# is writable. QEMU holds all guest disk changes in a shared qcow2 overlay.
set -euo pipefail
umask 077
if [[ $# != 1 ]]; then
    echo "Usage: GAMEBIRD_VM_DIR=/fresh/directory $0 /path/to/kit.img" >&2
    exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
vm="$here/../gamebird-vm"
boots=${GAMEBIRD_SMOKE_BOOTS:-2}
[[ "$boots" == 1 || "$boots" == 2 ]] || exit 2
access_test=${GAMEBIRD_SMOKE_NETWORK_ACCESS_TEST:-}
if [[ -n "$access_test" && ( ! -f "$access_test" || ${GAMEBIRD_SMOKE_SWITCHES:-1} != 1 ) ]]; then
    echo 'Supply an ARM network_access_vm executable and enable GAMEBIRD_SMOKE_SWITCHES=1.' >&2
    exit 2
fi
command -v ffmpeg >/dev/null || { echo 'ffmpeg is required for the framebuffer snapshots' >&2; exit 1; }
export GAMEBIRD_VM_DIR=${GAMEBIRD_VM_DIR:-$(mktemp -d -t gamebird-smoke.XXXXXXXX)}
mkdir -p "$GAMEBIRD_VM_DIR"
out=$(realpath "$GAMEBIRD_VM_DIR")
[[ -z $(ls -A "$out") ]] || { echo "Expected a fresh VM directory at $out" >&2; exit 1; }
"$vm/prepare.sh" "$1"

# Replace the VM-only hook in the VM's copy of the archive. It still invokes
# the normal QEMU compatibility hook. The original firmware remains unchanged.
stage="$out/probe"
mkdir -p "$stage/scripts/init-bottom"
install -m 0755 "$vm/guest-init-bottom.sh" "$stage/vm-default"
install -m 0644 "$here/smoke-guest.py" "$stage/vm-check.py"
probe_files=(vm-default vm-check.py scripts/init-bottom/gamebird-vm)
if [[ -n "$access_test" ]]; then
    install -m 0755 "$access_test" "$stage/vm-access"
    probe_files+=(vm-access)
fi
cat > "$stage/scripts/init-bottom/gamebird-vm" <<'GUEST'
#!/bin/sh
set -eu
[ "$(findmnt -n -M "${rootmnt:?}" -o FSTYPE)" = overlay ] || exit 1
units="$rootmnt/etc/systemd/system"
mkdir -p "$units/gbshell.service.d" "$units/multi-user.target.wants"
cp /vm-check.py "$rootmnt/etc/gamebird/vm-check.py"
if [ -x /vm-access ]; then
    cp /vm-access "$rootmnt/etc/gamebird/vm-access"
    chmod 0755 "$rootmnt/etc/gamebird/vm-access"
fi
cat > "$units/gbshell.service.d/99-vm.conf" <<'UNIT'
[Service]
ExecStart=
ExecStart=/home/gamebird/gamebird-shell/build/gbshell --presenter fbdev --fbdev /dev/fb0 --db /home/gamebird/gamebird-shell/data/catalog.db --defaults /home/gamebird/gamebird-shell/config/defaults.pi.json --systems-dir /home/gamebird/gamebird-shell/config/systems.d --settings /home/gamebird/gamebird-shell/config/user_settings.json
UNIT
cat > "$units/gamebird-smoke.service" <<'UNIT'
[Unit]
ConditionKernelCommandLine=gamebird.smoke=1
After=local-fs.target gbshell.service gblibd.service gamebird-grow-data.service nftables.service
[Service]
Type=simple
ExecStart=/usr/bin/python3 -I -u /etc/gamebird/vm-check.py
StandardOutput=tty
StandardError=inherit
TTYPath=/dev/ttyAMA0
ExecStopPost=/usr/bin/sync
ExecStopPost=/usr/bin/systemctl --no-block reboot
UNIT
ln -s ../gamebird-smoke.service "$units/multi-user.target.wants/gamebird-smoke.service"
exec /vm-default
GUEST
chmod 0755 "$stage/scripts/init-bottom/gamebird-vm"
(
    cd "$stage"
    printf '%s\n' "${probe_files[@]}" |
        cpio --quiet --owner=0:0 -o -H newc | gzip -n
) >> "$out/machine/initramfs8"

export GAMEBIRD_VM_KERNEL_ARGS='gamebird.smoke=1 systemd.mask=serial-getty@ttyAMA0.service systemd.show_status=no loglevel=3'
for ((boot=1; boot<=boots; boot++)); do
    if [[ $boot == "$boots" && ${GAMEBIRD_SMOKE_SWITCHES:-1} == 1 ]]; then
        GAMEBIRD_VM_KERNEL_ARGS+=' gamebird.switches=1'
    fi
    serial="$out/serial-$boot.log"
    echo "Starting offline boot $boot. Serial output at $serial"
    result=0
    timeout -k 15s "${GAMEBIRD_SMOKE_TIMEOUT:-600}s" "$vm/run.sh" --headless -- -no-reboot \
        </dev/null 2>&1 | tee "$serial" | sed -u -n '/GBSMOKE /p' || result=$?
    python3 - "$out" "$boot" <<'PY'
import base64
from pathlib import Path
import re
import subprocess
import sys
import zlib

out = Path(sys.argv[1])
boot = sys.argv[2]
serial = (out / f"serial-{boot}.log").read_bytes()
if header := re.search(rb"GBSMOKE SCREEN (\d+) (\d+) (16|32)", serial):
    width, height, depth = map(int, header.groups())
    blocks = re.findall(rb"GBFRAME ([A-Za-z0-9+/=]+)", serial)
    raw = zlib.decompress(base64.b64decode(b"".join(blocks), validate=True))
    if len(raw) != width * height * (depth // 8):
        sys.exit("Incomplete framebuffer capture")
    screenshot = out / f"wizard-{boot}.png"
    subprocess.run(["ffmpeg", "-v", "error", "-nostdin", "-f", "rawvideo", "-pix_fmt",
                    "rgb565le" if depth == 16 else "bgr0", "-s", f"{width}x{height}",
                    "-i", "pipe:0", "-frames:v", "1", "-threads", "1", str(screenshot)],
                   input=raw, check=True)
    print("Framebuffer snapshot", screenshot)
if not header or b"GBSMOKE PASS" not in serial:
    sys.exit("Guest checks failed or timed out. Inspect the serial log.")
if boot == "2":
    def ids(log):
        match = re.search(rb"GBSMOKE ID ([0-9a-f]{16}) BOOT ([0-9a-f-]{36})", log)
        if not match:
            sys.exit("No machine identity report")
        return match.groups()
    first, previous_boot = ids((out / "serial-1.log").read_bytes())
    second, this_boot = ids(serial)
    if first != second or previous_boot == this_boot:
        sys.exit("Machine identity did not survive a distinct boot")
    print("Verified persistent machine identity across two boots")
PY
    [[ $result == 0 ]] || { echo "QEMU exited with $result" >&2; exit "$result"; }
    if [[ -n "$access_test" && "$boot" == "$boots" ]]; then
        grep -q 'GBSMOKE SAMBA UI PASS' "$serial" || { echo 'Missing Network Access UI test' >&2; exit 1; }
    fi
done
