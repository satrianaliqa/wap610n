#!/bin/sh
DIAG_LOG=/bin/diag_log.sh
[ -r /lib/wap610n_conf.sh ] && . /lib/wap610n_conf.sh

# Apply low-memory sysctl tunings
if [ -f /etc/sysctl.conf ] && [ -x /sbin/sysctl ]; then
	/sbin/sysctl -p /etc/sysctl.conf >/dev/null 2>&1 || true
fi

# Apply persisted timezone early
if [ -x /bin/router_apply.sh ]; then
	/bin/router_apply.sh tz >/dev/null 2>&1 || true
fi

TELNET_EN=$(wap_sysconf_get Telnet_Enabled 0)
SSH_EN=$(wap_sysconf_get SSH_Enabled 1)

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
						_db_locked=0
						if [ -x /bin/config_lock.sh ] && /bin/config_lock.sh $$ >/dev/null 2>&1; then
							_db_locked=1
						fi
						if [ ! -x /bin/config_lock.sh ] || [ "$_db_locked" = "1" ]; then
							if cp -f "/etc/dropbear/$keyname" "/mnt/jffs2/dropbear/$keyname" 2>/dev/null; then
								chmod 600 "/mnt/jffs2/dropbear/$keyname" 2>/dev/null || true
								HOSTKEY_GENERATED=1
							fi
							if [ "$_db_locked" = "1" ] && [ -x /bin/config_unlock.sh ]; then
								/bin/config_unlock.sh $$ >/dev/null 2>&1 || true
							fi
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
			SSHJ_EN=$(wap_sysconf_get SSHJ_Enabled 0)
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
			if [ -s /mnt/jffs2/wpkg/auto.list ] && [ -x /bin/wpkg ]; then
				(
					c=0
					while [ ! -f /tmp/init_done ] && [ "$c" -lt 45 ]; do
						sleep 1
						c=$((c + 1))
					done
					r=0
					while ! route -n 2>/dev/null | awk '$1 == "0.0.0.0" { f=1 } END { exit !f }' && [ "$r" -lt 60 ]; do
						sleep 5
						r=$((r + 1))
					done
					route -n 2>/dev/null | awk '$1 == "0.0.0.0" { f=1 } END { exit !f }' && /bin/wpkg restore
				) </dev/null >/tmp/wpkg_restore.log 2>&1 &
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
