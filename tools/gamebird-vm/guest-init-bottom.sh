#!/bin/sh

case "${1:-}" in
  prereqs) exit 0 ;;
esac

# QEMU interprets timer activation as an immediate reset. Keep the kernel
# driver available so the guest can still shut down and restart normally.
manager="${rootmnt:?}/etc/systemd/system.conf.d"
mkdir -p "$manager"
cat > "$manager/99-gamebird-vm.conf" <<'EOF'
[Manager]
RuntimeWatchdogSec=0
RebootWatchdogSec=0
KExecWatchdogSec=0
EOF

if [ ! -d /sys/class/graphics/fb0 ]; then
  exit 0
fi

# Preserve the handheld's normal service and its /dev/gamebirdfb path.
rules="$rootmnt/etc/udev/rules.d"
mkdir -p "$rules"
cat > "$rules/99-z-gamebird-vm.rules" <<'EOF'
SUBSYSTEM=="graphics", KERNEL=="fb0", GROUP="video", MODE="0660", SYMLINK+="gamebirdfb"
EOF
