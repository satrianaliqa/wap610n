#!/bin/sh

# Get current Passphrase
existing=""
curr=""
newPass=""

curr=`awk -F "=" '/^NonProc_WPA_Personal_PSK/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str; exit}' "$CONFIGS_PATH/wlan0.conf" 2>/dev/null`
# If it's not empty, abort
if [ -z "$curr" ]
then		
	newPass=`get_env_param ethaddr | tr "[:lower:]" "[:upper:]" | tr -d :`
	# make sure the passprase was not deleted
	if [ -z "$newPass" ]
	then
		echo "ERROR:MAC Address hasn't been found, Aborting"
		return
	else
		# writing passphrase into wlan0.conf
		_p_locked=0
		if [ -x /bin/config_lock.sh ] && /bin/config_lock.sh $$ >/dev/null 2>&1; then
			_p_locked=1
		fi
		if [ -x /bin/config_lock.sh ] && [ "$_p_locked" = "0" ]; then
			echo "ERROR: Could not acquire config lock, Aborting"
			return
		fi
		_tmpwlan="/tmp/tmpwlan.conf.$$"
		_tmphostapd="/tmp/tmphostapd.conf.$$"
		grep -v "^NonProc_WPA_Personal_PSK" /tmp/wlan0.conf > "$_tmpwlan"
		echo "NonProc_WPA_Personal_PSK = $newPass" >> "$_tmpwlan"
		chmod 600 "$_tmpwlan" 2>/dev/null || true
		mv -f "$_tmpwlan" "$CONFIGS_PATH/wlan0.conf"
		cp -p "$CONFIGS_PATH/wlan0.conf" /tmp/wlan0.conf
		chmod 600 /tmp/wlan0.conf 2>/dev/null || true
		
		
		# change passphrase in hostapd if setup is WPA
		if [ -f "$CONFIGS_PATH/hostapd0.conf" ]; then
			if grep -q '^wpa_passphrase=' "$CONFIGS_PATH/hostapd0.conf"; then
				awk -v np="$newPass" '/^wpa_passphrase=/ { print "wpa_passphrase=" np; next } { print }' "$CONFIGS_PATH/hostapd0.conf" > "$_tmphostapd"
			else
				# Insert new passphrase before wpa_group_rekey, or append if absent
				awk -v np="$newPass" 'BEGIN { done=0 } !done && /wpa_group_rekey/ { print "wpa_passphrase=" np; done=1 } { print } END { if (!done) print "wpa_passphrase=" np }' "$CONFIGS_PATH/hostapd0.conf" > "$_tmphostapd"
			fi
			chmod 600 "$_tmphostapd" 2>/dev/null || true
			mv -f "$_tmphostapd" "$CONFIGS_PATH/hostapd0.conf"
			verify_pass=`awk -F "=" '/^wpa_passphrase=/ { print $2; exit }' "$CONFIGS_PATH/hostapd0.conf"`
			if [ "$verify_pass" != "$newPass" ]; then
				if [ "$_p_locked" = "1" ] && [ -x /bin/config_unlock.sh ]; then
					/bin/config_unlock.sh $$ >/dev/null 2>&1 || true
				fi
				echo ERROR: Writing passphrase into the hostapd0.conf is failed
				return
			fi
		fi
		if [ "$_p_locked" = "1" ] && [ -x /bin/config_unlock.sh ]; then
			/bin/config_unlock.sh $$ >/dev/null 2>&1 || true
		fi
		
		# Files will be saved only once in init process, Flag will down by the mtlk_init.sh
		if [ ! -e /tmp/NeedSave.txt ]
		then
			echo 1 > /tmp/NeedSave.txt
		fi	
	fi
fi



