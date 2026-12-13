#!/bin/sh
[ -r /lib/wap610n_conf.sh ] && . /lib/wap610n_conf.sh

# BclSockServer exposes unauthenticated TCP:1111 + UDP:69 debug/shell commands
# and spins 2 runnable threads inflating idle load avg. Disabled by default;
# only start if explicitly opted-in via BCL_Enabled = 1 in sys.conf.
BCL_ENABLED=$(wap_sysconf_get BCL_Enabled 0)
if [ "$BCL_ENABLED" = "1" ] && [ -x "$BCL_PATH/BclSockServer" ]; then
	echo "Starting BCL Server..."
	if [ -e /bin/nice ]; then
		nice -n 18 "$BCL_PATH/BclSockServer" > /dev/null 2>&1 &
	else
		"$BCL_PATH/BclSockServer" > /dev/null 2>&1 &
	fi
fi

if [ "$BCL_ENABLED" = "1" ] && [ -n "$WLAN_NUM_BANDS" ] && [ "$WLAN_NUM_BANDS" = "2" ] && [ -x "$BCL_PATH/bcl2" ]; then
	# Start the second BCL server
	if [ -e /bin/nice ]; then
		nice -n 18 "$BCL_PATH/bcl2" > /dev/null 2>&1 &
	else
		"$BCL_PATH/bcl2" > /dev/null 2>&1 &
	fi
fi

# Note: GoAhead Web Server (webs) on Port 80 is supervised by /etc/inittab
# (::respawn:/root/mtlk/web/run_webs.sh). Signal SIGHUP so webs reloads
# wireless/system state once wireless daemons are initialized.
killall -HUP webs 2>/dev/null || true

# Start single instance of web memory monitor
if ! ps | grep -v grep | grep -q 'monitor_web.sh'; then
	/root/mtlk/web/monitor_web.sh &
fi
