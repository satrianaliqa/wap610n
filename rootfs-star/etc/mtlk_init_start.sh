#!/bin/sh
DIAG_LOG=/bin/diag_log.sh

# Apply low-memory sysctl tunings
if [ -f /etc/sysctl.conf ] && [ -x /sbin/sysctl ]; then
	/sbin/sysctl -p /etc/sysctl.conf >/dev/null 2>&1 || true
fi

# Apply persisted timezone early
if [ -x /bin/router_apply.sh ]; then
	/bin/router_apply.sh tz >/dev/null 2>&1 || true
fi

# Helper to read persisted sys.conf boolean flags (defaults to 1 if unset)
get_sys_conf_val() {
	key="$1"
	def="$2"
	val=""
	for cf in /mnt/jffs2/sys.conf /root/mtlk/etc/sys.conf; do
		if [ -f "$cf" ]; then
			val=$(awk -F= -v k="$key" '{
				lhs=$1; gsub(/^[ \t]+|[ \t]+$/, "", lhs);
				if (lhs == k) {
					rhs=$2; gsub(/^[ \t]+|[ \t\r]+$/, "", rhs);
					print rhs;
				}
			}' "$cf" 2>/dev/null | tail -n 1)
			[ -n "$val" ] && break
		fi
	done
	if [ -n "$val" ]; then
		echo "$val"
	else
		echo "$def"
	fi
}

TELNET_EN=$(get_sys_conf_val Telnet_Enabled 1)
SSH_EN=$(get_sys_conf_val SSH_Enabled 1)

# 1. Start Telnet daemon with root shell FIRST (Port 23) if enabled
if [ "$TELNET_EN" != "0" ] && ! pidof telnetd >/dev/null 2>&1; then
	$DIAG_LOG "early boot: starting Telnet daemon on port 23" 2>/dev/null || true
	telnetd -l /bin/login &
fi

# 2. Prepare Dropbear SSH keys and start daemon (Port 22) if enabled
if [ -x /usr/sbin/dropbear ] && [ -d /tmp ]; then
	(
		LOCKDIR=/tmp/dropbear_init.lock
		if mkdir "$LOCKDIR" 2>/dev/null; then
			trap 'rmdir "$LOCKDIR" 2>/dev/null || true' 0
			mkdir -p /etc/dropbear /mnt/jffs2/dropbear 2>/dev/null || true
			chmod 700 /etc/dropbear /mnt/jffs2/dropbear 2>/dev/null || true
			HOSTKEY_GENERATED=0
			for keyname in dropbear_ed25519_host_key; do
				if [ -f "/mnt/jffs2/dropbear/$keyname" ]; then
					cp -f "/mnt/jffs2/dropbear/$keyname" "/etc/dropbear/$keyname" 2>/dev/null || true
				elif [ ! -f "/etc/dropbear/$keyname" ] && [ -x /usr/bin/dropbearkey ]; then
					/usr/bin/dropbearkey -t ed25519 -f "/etc/dropbear/$keyname" >/dev/null 2>&1 || true
					if [ -f "/etc/dropbear/$keyname" ] && [ -d /mnt/jffs2/dropbear ]; then
						if cp -f "/etc/dropbear/$keyname" "/mnt/jffs2/dropbear/$keyname" 2>/dev/null; then
							chmod 600 "/mnt/jffs2/dropbear/$keyname" 2>/dev/null || true
							HOSTKEY_GENERATED=1
						fi
					fi
				fi
				[ -f "/etc/dropbear/$keyname" ] && chmod 600 "/etc/dropbear/$keyname" 2>/dev/null || true
			done
			if [ -f "/mnt/jffs2/dropbear/dropbear_rsa_host_key" ]; then
				cp -f "/mnt/jffs2/dropbear/dropbear_rsa_host_key" "/etc/dropbear/dropbear_rsa_host_key" 2>/dev/null || true
				chmod 600 "/etc/dropbear/dropbear_rsa_host_key" 2>/dev/null || true
			fi
			if [ -f /mnt/jffs2/dropbear/authorized_keys ]; then
				mkdir -p /root/.ssh 2>/dev/null || true
				chmod 700 /root /root/.ssh 2>/dev/null || true
				cp -f /mnt/jffs2/dropbear/authorized_keys /root/.ssh/authorized_keys 2>/dev/null || true
				chmod 600 /root/.ssh/authorized_keys 2>/dev/null || true
			fi
			if [ "$SSH_EN" != "0" ] && ! pidof dropbear >/dev/null 2>&1; then
				$DIAG_LOG "early boot: starting Dropbear SSH daemon on port 22" 2>/dev/null || true
				/usr/sbin/dropbear -R -p 22 >/dev/null 2>&1 &
			fi
			if [ "$HOSTKEY_GENERATED" = "1" ] && [ -x /bin/config_save.sh ]; then
				(
					c=0
					while [ ! -f /tmp/init_done ] && [ "$c" -lt 45 ]; do
						sleep 1
						c=$((c + 1))
					done
					/bin/config_save.sh >/dev/null 2>&1 || true
				) </dev/null >/dev/null 2>&1 &
			fi
			SSHJ_EN=""
			for conf in /mnt/jffs2/sys.conf /tmp/sys.conf; do
				if [ -f "$conf" ] && [ -z "$SSHJ_EN" ]; then
					SSHJ_EN=$(sed -n 's/^[[:space:]]*SSHJ_Enabled[[:space:]]*=[[:space:]]*\([01]\).*/\1/p' "$conf" 2>/dev/null | tail -n 1)
				fi
			done
			if [ "$SSHJ_EN" = "1" ] && [ -x /bin/sshj_tunnel.sh ]; then
				$DIAG_LOG "early boot: scheduling ssh-j.com reverse tunnel" 2>/dev/null || true
				(
					c=0
					while [ ! -f /tmp/init_done ] && [ "$c" -lt 45 ]; do
						sleep 1
						c=$((c + 1))
					done
					/bin/sshj_tunnel.sh start
				) </dev/null >/dev/null 2>&1 &
			fi
			if [ -x /bin/timesync.sh ]; then
				/bin/timesync.sh </dev/null >/dev/null 2>&1 &
			fi
			if [ -x /mnt/jffs2/rc.local ]; then
				$DIAG_LOG "early boot: scheduling /mnt/jffs2/rc.local" 2>/dev/null || true
				(
					c=0
					while [ ! -f /tmp/init_done ] && [ "$c" -lt 45 ]; do
						sleep 1
						c=$((c + 1))
					done
					/mnt/jffs2/rc.local
				) </dev/null >/tmp/rc_local.log 2>&1 &
			fi
		fi
	) &
fi

# 3. Add a link for the RW fs mountpoint
ln -s /mnt/jffs2 /tmp/jffs2 2>/dev/null || true

# 4. Change to mtlk etc and run init scripts
cd /root/mtlk/etc
. ./mtlk_init.sh
