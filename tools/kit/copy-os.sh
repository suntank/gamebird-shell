#!/bin/bash
# Runs as PID 1 only inside a disposable offline QEMU VM.
set -euo pipefail
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
export LC_ALL=C
trap 'echo COPY-FAILED-$LINENO; sync; reboot -f' ERR
grep -qw gamebird.copy=1 /proc/cmdline
test "$(cat /sys/class/block/vdb/size)" = 20971520
test "$(blkid -s LABEL -o value /dev/vdb)" = rootfs
mount -t ext4 /dev/vdb /mnt
echo COPY-BEGIN
# Don't even stage secrets, mutable state or old build files on the target.
rsync -aHAXx --numeric-ids --info=progress2 --checksum-choice=none --exclude-from=- / /mnt/ <<'FILTERS'
/copy-os
/usr/lib/arm-linux-gnueabihf/libretro/bsnes_mercury_performance_libretro.so
/lost+found
/CMakeLists.txt
/src
/home/*
/root/*
/media/*
/mnt/*
/data/*
/run/*
/sys/*
/dev/*
/proc/*
/tmp/*
/var/swap
/swapfile
/var/tmp/*
/var/backups/*
/var/log/*
/var/mail/*
/var/spool/cron/crontabs/*
/var/cache/apt/*
/var/cache/samba/*
/var/cache/debconf/passwords.dat*
/var/lib/apt/lists/*
/var/lib/NetworkManager/*
/var/lib/bluetooth/*
/var/lib/alsa/*
/var/lib/dhcp/*
/var/lib/dhcpcd/*
/var/lib/samba/*
/var/lib/gamebird/*
/var/lib/cloud/*
/var/lib/systemd/random-seed
/var/lib/systemd/timers/*
/var/lib/systemd/rfkill/*
/var/lib/systemd/timesync/*
/var/lib/systemd/credential.secret
/var/lib/systemd/credentials/*
/var/lib/sudo/*
/var/lib/udisks2/*
/var/lib/wtmpdb/*
/var/lib/dbus/machine-id
/var/lib/logrotate/status
/var/lib/private/*
/var/lib/misc/*
/etc/ssl/private/*
/etc/ssl/certs/ssl-cert-snakeoil.pem
/etc/machine-id
/etc/ssh/ssh_host*
/etc/NetworkManager/system-connections/*
/etc/wpa_supplicant/*.conf
/etc/shadow*
/etc/gshadow*
/etc/passwd-
/etc/group-
/etc/subuid-
/etc/subgid-
/etc/adjtime
/etc/samba/smb.conf*
/etc/gamebird/*
/etc/systemd/system/getty@tty1.service.d/*
/etc/systemd/system/gbshell.service.d/*
/etc/systemd/system/*.wants/data-system-swap-swapfile.swap
/etc/systemd/system/data-system-swap-swapfile.swap
/etc/systemd/system/*.wants/smbd.service
/etc/systemd/system/*.wants/nmbd.service
/etc/systemd/system/*.wants/ssh*.service
/etc/systemd/system/*.wants/ssh.socket
/etc/systemd/system/*.wants/samba*.service
/etc/systemd/system/*.wants/winbind.service
/etc/systemd/system/sshd.service
/etc/**/*.bak*
/etc/*.bak*
/etc/**/*.before*
/etc/*.before*
/etc/**/*codex*
/etc/*codex*
/etc/**/*gamebird-vm*
/etc/**/*~
/etc/*~
FILTERS
cd /mnt
echo COPY-SCAN
find etc var usr/local \( -iname '*gamebird*' -o -iname '*bak*' -o -iname '*.old*' -o -iname '*before*' -o -iname '*.pem' -o -iname '*.key' -o -iname '*vm.conf' -o -iname '*codex*' \) ! -path 'etc/ssl/certs/*'
cd /
sync
umount /mnt
echo COPY-COMPLETE
reboot -f
