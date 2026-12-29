#!/bin/sh

echo "Start apps init"

NETWORK_TYPE=`awk -F "=" '/^network_type/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str}' /tmp/wlan0.conf`
#Jacky.Yang 14-Oct-2008, If wireless is unconfigured, we doesn't want connect to default ssid.
unconfigured=`awk -F "=" '/^unconfigured/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str}' /tmp/wlan0.conf`
# Activates the Supplicant if in STA mode.
if [ "$NETWORK_TYPE" = "0" ]
then
	# Jacky.Yang 22-May-2009, drop NeverConnected tag, because we have some mechanism to cover it.
	# if the STA was never connected to an AP (after restore default) dont activate Supplicant
	#NeverConnected=`awk -F "=" '/^NeverConnected/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str}' /tmp/wlan0.conf`	
	#if [ "$NeverConnected" != "1" ]
	#then
		if [ -z "$BRIDGE_MODE" ]
		then
			BRIDGE_MODE=`awk -F "=" '/^BridgeMode/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str}' /tmp/sys.conf`
		fi
		
		if ! pidof wpa_supplicant >/dev/null 2>&1
		then
			mkdir -p /var/run/wpa_supplicant 2>/dev/null || true
			ROUTER_MODE=`awk -F "=" '/^ROUTER_MODE/ {str = $2; gsub(/[ \t\r]/, "", str); print str}' /mnt/jffs2/router.conf 2>/dev/null | tail -n 1`
			if [ "$ROUTER_MODE" = "wisp" ]; then
				# In WISP Client Router mode, wlan0 is WAN (not bridged to br0)
				if [ "$unconfigured" = "1" ]; then
					echo "Wireless is unconfigured, clearing supplicant config."
					echo > /mnt/jffs2/wpa_supplicant0.conf
				fi
				$WPA_APPS_PATH/wpa_supplicant -Dwext -iwlan0 -c $WPA_CONFIGS_PATH/wpa_supplicant0.conf > /dev/null 2>/dev/null &
			elif [ "$BRIDGE_MODE" != "0" ]
			then
				# if the bridge mode is mac_clon
				if [ "$BRIDGE_MODE" = "3" ] && [ -e /tmp/mac_cloning.addr ]
				then
					macl=`cat /tmp/mac_cloning.addr`
					$WPA_APPS_PATH/wpa_supplicant -Dwext -bbr0 -iwlan0 -c $WPA_CONFIGS_PATH/wpa_supplicant0.conf -p maclone=$macl > /dev/null 2>/dev/null &
				else
					#Jacky.Yang 6-Dec-2008, Try to fix WET610N sometime use quickly connection to connect to default ssid.
					if [ "$unconfigured" = "1" ]
					then
						echo "Wireless is unconfigured, try to prevent get default ssid dhcp server."
						echo > /mnt/jffs2/wpa_supplicant0.conf
						#killall -HUP wpa_supplicant
					fi
					$WPA_APPS_PATH/wpa_supplicant -Dwext -bbr0 -iwlan0 -c $WPA_CONFIGS_PATH/wpa_supplicant0.conf > /dev/null 2>/dev/null &
				fi
			else
				$WPA_APPS_PATH/wpa_supplicant -Dwext -iwlan0 -c $WPA_CONFIGS_PATH/wpa_supplicant0.conf > /dev/null 2>/dev/null &
			fi
		else
			echo "WPA_SUPPLICANT_COUNT > 0"
		fi
	#else
	#	echo "Not activating supplicant - NeverConnected = 1"
	#fi		
fi



WPS_ON=`awk -F "=" '/^NonProc_WPS_ActivateWPS/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str}' /tmp/wlan0.conf`
# Bring up WPS or standalone hostapd/wpa_supplicant 
if [ "$WPS_ON" = "1" ]
then 
	[ ! -e /tmp/wsccmd ] && ln -s  $WPA_APPS_PATH/wsccmd /tmp/wsccmd
	[ ! -e /tmp/mtlk_init_wps.sh ] && ln -s $ETC_PATH/mtlk_init_wps.sh /tmp/mtlk_init_wps.sh
	if [ "$WPS_PB" = "1" ]
	then
		[ ! -e /tmp/WPS_PBC.sh ] && ln -s $ETC_PATH/WPS_PBC.sh /tmp/WPS_PBC.sh
	fi
	if [ "$NETWORK_TYPE" = "2" ]
	then
		[ ! -e /tmp/hostapd ] && ln -s $WPA_APPS_PATH/hostapd /tmp/hostapd
		[ ! -e /tmp/hostapd.eap_user ] && ln -s $WPA_APPS_PATH/hostapd.eap_user /tmp/hostapd.eap_user
		[ ! -e /tmp/hostapd_cli ] && ln -s $WPA_APPS_PATH/hostapd_cli /tmp/hostapd_cli
		[ ! -e /tmp/template.conf ] && ln -s $WPA_APPS_PATH/template.conf /tmp/template.conf

	fi
	if [ "$NETWORK_TYPE" = "0" ]
	then
		[ ! -e /tmp/wpa_cli ] && ln -s $WPA_APPS_PATH/wpa_cli /tmp/wpa_cli
		[ ! -e /tmp/wpa_passphrase ] && ln -s $WPA_APPS_PATH/wpa_passphrase /tmp/wpa_passphrase
		[ ! -e /tmp/wpa_supplicant ] && ln -s $WPA_APPS_PATH/wpa_supplicant /tmp/wpa_supplicant
	
	fi
	[ ! -e /tmp/driver_API.tcl ] && [ -e $ETC_PATH/driver_api.tcl ] && ln -s $ETC_PATH/driver_api.tcl /tmp/driver_API.tcl
	[ ! -e /tmp/driver_api.tcl ] && [ -e $ETC_PATH/driver_api.tcl ] && ln -s $ETC_PATH/driver_api.tcl /tmp/driver_api.tcl
else
	# Activates the Hostapd 
	if [ "$NETWORK_TYPE" = "2" ]
	then
		if ! pidof hostapd >/dev/null 2>&1
		then
			if [ -x "$WPA_APPS_PATH/hostapd" ]; then
				$WPA_APPS_PATH/hostapd -d $WPA_CONFIGS_PATH/hostapd0.conf > /dev/null 2>/dev/null &
			fi
		else
			echo "HOSTAPD_COUNT > 0"
		fi
	fi
fi



# Run wps application 
if [ "$WPS_ON" = "1" ]
then
	if ! pidof wsccmd >/dev/null 2>&1
	then
		cd /tmp
		./mtlk_init_wps.sh
		./wsccmd 1 2 3 4 > /dev/null 2>/dev/null &
		#sleep 5
		if [ "$WPS_PB" = "1" ]
		then
			./WPS_PBC.sh $WPS_ON $NETWORK_TYPE &
		fi
		cd -
	else
		echo "WPS_COUNT > 0"
	fi
fi


echo "Finished apps init"
