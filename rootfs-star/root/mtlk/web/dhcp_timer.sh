#!/bin/sh

echo $$ > /tmp/dhcp_timer.pid 2>/dev/null || true
trap 'rm -f /tmp/dhcp_timer.pid 2>/dev/null || true' 0
trap 'exit 0' 1 2 15

limit="${1:-90}"
case "$limit" in
	''|*[!0-9]*) limit=90 ;;
esac

n=1
while [ "$n" -lt "$limit" ]
do
	sleep 1
	n=$(( n + 1 ))
done

killall -HUP webs 2>/dev/null || true
echo 1 > /var/dhcp_timeout
logger -t dhcp_timer "DHCP timeout after ${limit}s" 2>/dev/null || true
/root/mtlk/web/gui_wps_init.sh stop >/dev/null 2>&1 || true
rm -f /var/gui_wps_waiting
rm -f /var/success_get_ip
rm -f /var/assign_get_ip
rm -f /var/webCommit
