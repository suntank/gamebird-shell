#!/bin/bash
# QEMU PID 1 on the throwaway reference filesystem. The overlay is disabled.
set -eu
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
export LC_ALL=C
trap 'echo PROVISION-FAILED-$LINENO; sync; reboot -f' ERR
grep -qw gamebird.provision=1 /proc/cmdline
test "$(cat /sys/class/block/vdb/size)" = 20971520
test "$(blkid -s LABEL -o value /dev/vdb)" = rootfs
mount -t ext4 -o noatime /dev/vdb /mnt
if [ ! -e /mnt/etc/shadow ]; then
cd /mnt
awk -F: 'BEGIN {OFS=":"} {$2="!"; $3=20000; print}' /etc/shadow > etc/shadow
awk -F: 'BEGIN {OFS=":"} {$2="!"; print}' /etc/gshadow > etc/gshadow
chown root:shadow etc/{gshadow,shadow}
chmod 640 etc/{gshadow,shadow}
touch etc/machine-id etc/cloud/cloud-init.disabled
ln -s /etc/machine-id var/lib/dbus/machine-id
install -m 600 /dev/null var/cache/debconf/passwords.dat
printf 'gamebird\n' > etc/hostname
sed -i '/^127\.0\.1\.1/c127.0.1.1 gamebird' etc/hosts
printf '[global]\n    map to guest = Never\n' > etc/samba/smb.conf
cd /
fi
mkdir -p /mnt/provision
mount -t ext4 -o ro /dev/vdc /mnt/provision
for d in dev proc sys; do mount --rbind /$d /mnt/$d; done
mount -t tmpfs tmpfs /mnt/run
mount -t tmpfs tmpfs /mnt/tmp
mount -t tmpfs tmpfs /mnt/var/log
mount -t tmpfs tmpfs /mnt/var/lib/samba
# Any keys created by openssh-server's maintainer scripts stay in guest RAM.
mkdir /mnt/run/ssh-config
cp -a /mnt/etc/ssh/. /mnt/run/ssh-config
mount --bind /mnt/run/ssh-config /mnt/etc/ssh
echo PROVISION-BEGIN
cp /run/install.sh /mnt/run/install.sh
chroot /mnt /bin/bash /run/install.sh
for d in etc/ssh var/lib/samba var/log tmp run sys proc dev provision; do umount -R /mnt/$d; done
rmdir /mnt/provision
fstrim /mnt
sync
umount /mnt
echo PROVISION-COMPLETE
reboot -f
