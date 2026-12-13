#!/bin/sh

WPSHistory=/var/WPS_History

echo "" > $WPSHistory

LIMIT="${1:-180}"
case "$LIMIT" in
	*[!0-9]*|'') LIMIT=180 ;;
esac

n=1
while [ "$n" -lt "$LIMIT" ]
do
	IFS=. read -r CurrentTime _ < /proc/uptime 2>/dev/null || CurrentTime=0
	WPSCurrentStatus="-1"
	if [ -r /tmp/wps_current_status ] && IFS= read -r _wps_line < /tmp/wps_current_status 2>/dev/null; then
		case "$_wps_line" in
			*" = "*) WPSCurrentStatus="${_wps_line#* = }" ;;
		esac
	fi
	[ -z "$WPSCurrentStatus" ] && WPSCurrentStatus="-1"

	echo "$CurrentTime,$WPSCurrentStatus" >> $WPSHistory

	sleep 1
	n=$((n + 1))
done

/root/mtlk/web/gui_wps_init.sh stop
rm -f /var/gui_wps_waiting
rm -f /var/success_get_ip
rm -f /var/assign_get_ip
