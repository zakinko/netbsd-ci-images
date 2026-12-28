# linux.sh: mdadm for the Linux guest, and nothing that touches arrays by itself
ln -sf /dev/null /etc/udev/rules.d/64-md-raid-assembly.rules
udevadm control --reload
systemctl stop unattended-upgrades apt-daily.timer apt-daily-upgrade.timer
export DEBIAN_FRONTEND=noninteractive
echo 'DPkg::Lock::Timeout "600";' >/etc/apt/apt.conf.d/90lock
(apt-get -q update && apt-get -qy install --no-install-recommends mdadm) \
    >/root/apt.log 2>&1 || tail /root/apt.log
systemctl mask --now mdmonitor mdcheck_start.timer 2>/dev/null
uname -r
mdadm --version 2>&1
lsblk -d -o NAME,SIZE,LOG-SEC
