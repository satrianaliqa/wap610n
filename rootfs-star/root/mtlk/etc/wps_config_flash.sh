#!/bin/sh

#Jacky.Yang 14-Oct-2008, If wireless is unconfigured, we doesn't want connect to default ssid.
[ -r /lib/wap610n_conf.sh ] && . /lib/wap610n_conf.sh
unconfigured=$(wap_conf_get_file /tmp/wlan0.conf unconfigured "")
echo "wps_config_flash: unconfigured=$unconfigured"
if [ "$unconfigured" = '1' ]
then
	_WCF_LOCKED=0
	_wcf_unlock() {
		if [ "$_WCF_LOCKED" = "1" ] && [ -x /bin/config_unlock.sh ]; then
			/bin/config_unlock.sh $$ >/dev/null 2>&1 || true
			_WCF_LOCKED=0
		fi
		rm -f "/mnt/jffs2/wlan0.conf.tmp.$$" "/tmp/wlan0.conf.tmp.$$" 2>/dev/null || true
	}
	trap '_wcf_unlock' 0
	trap 'exit 130' 1 2 15

	if [ -x /bin/config_lock.sh ] && /bin/config_lock.sh $$ >/dev/null 2>&1; then
		_WCF_LOCKED=1
	fi
	#Jacky.Yang 23-Oct-2008, change unconfigured tag value to 0.
	if awk '!/^[ \t]*unconfigured[ \t]*=/' /mnt/jffs2/wlan0.conf > "/mnt/jffs2/wlan0.conf.tmp.$$" 2>/dev/null; then
		echo "unconfigured = 0" >> "/mnt/jffs2/wlan0.conf.tmp.$$"
		chmod 600 "/mnt/jffs2/wlan0.conf.tmp.$$" 2>/dev/null || true
		mv -f "/mnt/jffs2/wlan0.conf.tmp.$$" /mnt/jffs2/wlan0.conf
	fi
	if cp -f /mnt/jffs2/wlan0.conf "/tmp/wlan0.conf.tmp.$$" 2>/dev/null; then
		chmod 600 "/tmp/wlan0.conf.tmp.$$" 2>/dev/null || true
		mv -f "/tmp/wlan0.conf.tmp.$$" /tmp/wlan0.conf
	fi
	_wcf_unlock

	/bin/config_umount.sh
	/bin/config_mount.sh

	sleep 7
fi

