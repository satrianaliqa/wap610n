#!/bin/sh
cd /root/mtlk/etc || exit 1

#workaround to clean flag (mtlk_init_wls,sh)
if [ -e /tmp/init_done ]; then rm -f /tmp/init_done; fi

killall drvhlpr 2>/dev/null || true
A=`pidof drvhlpr 2>/dev/null`
	for a in $A ; do kill -9 $a 2>/dev/null || true ; done

killall WPS_PBC.sh 2>/dev/null || true
A=`ps | grep WPS_PBC.sh | grep -v grep | awk '{print $1}'`
	for a in $A ; do kill $a 2>/dev/null || true ; done
	sleep 1
	A=`ps | grep WPS_PBC.sh | grep -v grep | awk '{print $1}'`
	for a in $A ; do kill -9 $a 2>/dev/null || true ; done
	rm -rf /tmp/WPS_PBC_monitor.lock 2>/dev/null || true

#kill process waiting on gpio	
B=`awk -F "=" '/^WPS_PB/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str}' /tmp/HW.ini 2>/dev/null`
case "$B" in
	''|null) B=/dev/gpio13 ;;
	*[!0-9]*) : ;;
	*) B=/dev/gpio$B ;;
esac
if [ -n "$B" ] && [ "$B" != "/dev/gpio3" ]; then
	A=`ps | grep "cat ${B}" | grep -v grep | awk '{print $1}'`
	for a in $A ; do kill -9 $a 2>/dev/null || true ; done
fi
	
killall wsccmd 2>/dev/null || true
usleep 500000 2>/dev/null || sleep 1
A=`ps | grep wsccmd | grep -v grep | awk '{print $1}'`
for a in $A ; do kill -9 "$a" 2>/dev/null || true ; done

# Stop hostapd cleanly so mtlk_init_wls_apps.sh does not spawn a duplicate instance
killall hostapd 2>/dev/null || true
usleep 500000 2>/dev/null || sleep 1
A=`ps | grep hostapd | grep -v grep | awk '{print $1}'`
for a in $A ; do kill -9 "$a" 2>/dev/null || true ; done

#kill mtlk_wps_msgloop.tcl process
A=`ps | grep mtlk_wps_msgloop.tcl | grep -v grep | awk '{print $1}'`
	for a in $A ; do kill -9 "$a" 2>/dev/null || true ; done

#Delete fifo
for A in /tmp/WPS*; do
	[ -e "$A" ] || continue
	[ "$A" = /tmp/WPS_DEVICE_PIN ] && continue
	rm -rf "$A"
done

if [ -e /root/mtlk/etc ]
then
	apps_path="/root/mtlk/etc"
else 
	apps_path="/mnt/jffs2/etc"
fi

cd "$apps_path" || exit 1

# Source platform-specific settings
. ./mtlk_init_platform.sh

#restart wsccmd
(. ./mtlk_init_wls_apps.sh)

# Wait for wsccmd to recreate /tmp/WPS_CMD FIFO before signaling init_done
wps_wait=0
while [ $wps_wait -lt 10 ]; do
	[ -p /tmp/WPS_CMD ] && break
	usleep 500000 2>/dev/null || sleep 1
	wps_wait=`expr $wps_wait + 1`
done

#restart drvhlpr only if not already running
if ! pidof drvhlpr >/dev/null 2>&1; then
	/bin/sh ./mtlk_drvhlpr.sh &
fi

cd - >/dev/null 2>&1 || true

# raise the init-done flag (used by dhcp and wps for syncing)
echo 1 > /tmp/init_done

