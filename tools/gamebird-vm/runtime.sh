# Prefer the workspace-local QEMU packages when available.
runtime=${GAMEBIRD_VM_RUNTIME:-"$script_dir/../../build/gamebird-vm/runtime/root"}
qemu_data=()
if [[ -x "$runtime/usr/bin/qemu-system-aarch64" ]]; then
  lib_dir="$runtime/usr/lib/$(uname -m)-linux-gnu"
  export LD_LIBRARY_PATH="$lib_dir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
  export QEMU_MODULE_DIR="$lib_dir/qemu"
  export PATH="$runtime/usr/bin:$PATH"
  qemu_data=(-L "$runtime/usr/share/qemu")
fi
