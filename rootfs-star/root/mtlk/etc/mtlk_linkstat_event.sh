#!/bin/sh

LAST_STATUS=`awk -F "=" '/^WLSLinksStatus/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str}' /tmp/wls_link_stat 2>/dev/null`
NETWORK_TYPE=`awk -F "=" '/^network_type/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str}' /tmp/wlan0.conf 2>/dev/null`
STATIC_IP=`awk -F "=" '/^ip_config_method/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str}' /tmp/sys.conf 2>/dev/null`
EthDownUp=`awk -F "=" '/^EthDownUp/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str}' /tmp/wlan0.conf 2>/dev/null`

stop_dhcp_timer() {
	if [ -f /tmp/dhcp_timer.pid ]; then
		old_tp=$(cat /tmp/dhcp_timer.pid 2>/dev/null)
		case "$old_tp" in
			''|*[!0-9]*) ;;
			*) kill "$old_tp" 2>/dev/null || true ;;
		esac
		rm -f /tmp/dhcp_timer.pid 2>/dev/null || true
	fi
}

signal_force_ethpc() {
	if [ -r /var/run/force_ethpc_renew_ip ]; then
		fpid=$(cat /var/run/force_ethpc_renew_ip 2>/dev/null)
		case "$fpid" in
			''|*[!0-9]*)
				killall -USR1 force_ethpc_renew_ip 2>/dev/null || true
				;;
			*)
				kill -USR1 "$fpid" 2>/dev/null || killall -USR1 force_ethpc_renew_ip 2>/dev/null || true
				;;
		esac
	fi
}

if [ "$1" = 'w1' ]
then
	logger -t linkstat "Wireless Link is UP" 2>/dev/null || true
	echo "WLSLinksStatus = 1" > /tmp/wls_link_stat
	if [ "$NETWORK_TYPE" = "0" ]
	then
		# If this DOWN/UP is caused by site survey or WPS, do not renew IP
		if [ -e /var/scanning ]; then
			logger -t linkstat "WLAN UP after site survey; skip DHCP renew" 2>/dev/null || true
		elif [ -e /var/wpsRunning ]; then
			logger -t linkstat "WLAN UP during WPS; skip DHCP renew" 2>/dev/null || true
		else
			if [ "$STATIC_IP" = "0" ]
			then
				logger -t linkstat "DHCP renew triggered on link UP" 2>/dev/null || true
				killall -USR1 udhcpc 2>/dev/null || true
				stop_dhcp_timer
				/root/mtlk/web/dhcp_timer.sh 90 </dev/null >/dev/null 2>&1 &
			fi
		fi

		# Force PC connected at ethernet port of station to renew IP (non-blocking)
		if [ -e /var/scanning ]; then
			rm -f /var/scanning
		elif [ -e /var/firmware_upgrading ]; then
			logger -t linkstat "Firmware upgrade active; skip Ethernet PHY cycle" 2>/dev/null || true
		elif [ -e /var/wpsRunning ]; then
			logger -t linkstat "WPS active; skip Ethernet PHY cycle" 2>/dev/null || true
		else
			if [ -e /var/run/force_ethpc_renew_ip ]
			then
				signal_force_ethpc
			fi
			if [ "$EthDownUp" = "1" ]
			then
				(
					sleep 10
					cur_st=`awk -F "=" '/^WLSLinksStatus/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str}' /tmp/wls_link_stat 2>/dev/null`
					if [ "$cur_st" = "1" ] && [ ! -e /var/firmware_upgrading ] && [ ! -e /var/wpsRunning ]; then
						/root/mtlk/etc/force_ethpc_renew_ip >/dev/null 2>&1 &
					fi
				) </dev/null >/dev/null 2>&1 &
			fi
		fi
	fi
	exit 0
fi

if [ "$1" = 'w0' ]
then
	logger -t linkstat "Wireless Link is DOWN" 2>/dev/null || true
	echo "WLSLinksStatus = 0" > /tmp/wls_link_stat
	stop_dhcp_timer
	if [ -e /var/run/force_ethpc_renew_ip ]
	then
		signal_force_ethpc
	fi
	exit 0
fi

logger -t linkstat "Unknown event: $1" 2>/dev/null || true
exit 0


