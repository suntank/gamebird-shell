#!/bin/bash
# Never execute a target maintainer script on the build host.
set -euo pipefail
[[ $EUID == 0 && $(dpkg --print-architecture) == armhf ]]
grep -qw gamebird.provision=1 /proc/cmdline
export HOME=/root LANG=C LC_ALL=C DEBIAN_FRONTEND=noninteractive
export APT_LISTCHANGES_FRONTEND=none DPKG_COLORS=never SYSTEMD_OFFLINE=1
cd /provision
if [[ -d updates ]]; then
    printf '#!/bin/sh\nexit 101\n' > /usr/sbin/policy-rc.d
    chmod 755 /usr/sbin/policy-rc.d
    mkdir -p /var/cache/apt/archives/partial /var/lib/apt/lists/partial /var/log/apt
    apt-get --no-install-recommends -o Dpkg::Options::=--force-unsafe-io -o Dpkg::Options::=--force-confold \
        -o DPkg::Use-Pty=0 -o 'Acquire::Languages=none' -y install ./updates/*.deb ./security/*.deb ./custom/*.deb
    apt-mark hold libretro-bsnes-mercury-performance
    dpkg-query -W -f='${Package}\t${Version}\n' > /run/versions
    awk -F "\t" 'NR==FNR {ver[$1]=$2; next} ver[$1] != $3 {print "Mismatch", $1; err=1} END {exit err}' /run/versions /provision/upgrades.tsv
    rm /usr/sbin/policy-rc.d
fi
dpkg --audit | tee /run/audit
test ! -s /run/audit
apt-get check
if [[ ! -d root ]]; then exit 0; fi
cd /
rsync -a --chown=root:root --chmod=D755 /provision/root/ /
install -d -m 750 -o gamebird -g gamebird /home/gamebird
install -d -m 755 /home/gamebird/.config /home/gamebird/.config/retroarch
chown gamebird:gamebird /home/gamebird/.config
for file in /etc/skel/.bash* /etc/skel/.profile; do
    install -o gamebird -g gamebird -m 644 "$file" /home/gamebird/
done
# The blanket OEM administrator exception is inappropriate for a shipping kit.
rm -f /etc/sudoers.d/010_pi-nopasswd
if id -nG gamebird | grep -qw sudo; then gpasswd -d gamebird sudo; fi
# dbus postinst can replace the empty ID's symlink. No build credentials
# or cached Samba state may survive package installation.
rm -f /var/lib/dbus/machine-id /var/cache/samba/*.tdb /var/cache/samba/browse.dat
ln -s /etc/machine-id /var/lib/dbus/machine-id
rm -f /var/swap /var/cache/apt/{pkgcache,srcpkgcache}.bin
install -d -m 0755 /run/samba /var/lib/samba
rm -f /etc/{shadow,gshadow,passwd,group}- /etc/ssh/ssh_host_* /etc/localtime
ln -s /usr/share/zoneinfo/Etc/UTC /etc/localtime
printf 'Etc/UTC\n' >/etc/timezone
install -d -m 755 /var/lib/systemd/timesync /etc/gamebird
if ! grep -q ^/data/system/timesync /etc/fstab; then
    echo '/data/system/timesync /var/lib/systemd/timesync none bind,x-systemd.requires-mounts-for=/data 0 0' >> /etc/fstab
fi
if ! grep -q gamebird-hud.nft /etc/nftables.conf; then
    printf '\ninclude "/etc/gamebird/gamebird-hud.nft"\n' >>/etc/nftables.conf
fi
# Remove only activation links. The owner-controlled services use separate
# configurations, credentials, and boot conditions.
for name in ssh.service ssh.socket sshd.service sshswitch.service regenerate_ssh_host_keys.service smbd.service nmbd.service samba-ad-dc.service winbind.service; do
    rm -f /etc/systemd/system/*.wants/"$name"
done
if [[ -f /etc/resolv.conf && ! -L /etc/resolv.conf ]]; then
    printf '# Managed by NetworkManager\n' >/etc/resolv.conf
fi
systemctl --root=/ enable nftables.service gbshell.service gblibd.service gbhud.service gamebird-grow-data.service gamebird-panel-access.service gamebird-tv-mode.service gamebird-identity.service gamebird-ssh.service gamebird-samba.service gamebird-update-check.timer
visudo -c
testparm -s /etc/gamebird/smb.conf >/dev/null
/usr/local/lib/gamebird/gbsplash --check-image /usr/share/gamebird/boot/splash.rgb565
sha256sum -c etc/gamebird/boot-splash.sha256
(cd /home/gamebird/gamebird-shell/build && sha256sum -c shell-payload.sha256)
sha256sum -c --quiet etc/gamebird/kit-build.sha256
sha256sum -c /provision/protected-cores.sha256
test ! -s /etc/machine-id
test -L /var/lib/dbus/machine-id
test ! -e /var/swap
test -d /usr/lib/python3/dist-packages/pygame
for exe in /home/gamebird/gamebird-shell/build/gb* /usr/bin/retroarch /usr/lib/arm-linux-gnueabihf/libretro/bsnes_mercury_performance_libretro.so; do
    echo "Checking $exe"
    ldd "$exe" > /run/deps
    if grep 'not found' /run/deps; then exit 1; fi
done
find /etc /var /usr/local \( -iname '*backup*' -o -iname '*.old*' -o -iname '*.bak*' -o -iname '*before*' -o -iname '*.key' -o -iname '*vm.conf' -o -iname '*codex*' \)
