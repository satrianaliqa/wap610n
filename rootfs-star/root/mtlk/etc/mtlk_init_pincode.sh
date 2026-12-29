#!/bin/sh

existing=""
curr=""
newPinCode=""

# Get current Pin_Code
curr=`awk -F "=" '/^NonProc_WPS_DevicePIN/ {str = $2; gsub(/ /, "", str); sub(/\r/, "", str); print str; exit}' "$CONFIGS_PATH/wlan0.conf" 2>/dev/null`
# If it's not empty, abort
if [ -z "$curr" ]
then	
	newPinCode=`get_env_param device_pin_code`
	# make sure the passprase was not deleted
	if [ -z "$newPinCode" ]
	then
		echo "make_device_pin:Could not retrieve DevicePIN from ENV, setting default 12345670."
		newPinCode=12345670
	fi
	
	_pin_locked=0
	if [ -x /bin/config_lock.sh ] && /bin/config_lock.sh $$ >/dev/null 2>&1; then
		_pin_locked=1
	fi
	if [ -x /bin/config_lock.sh ] && [ "$_pin_locked" = "0" ]; then
		echo "make_device_pin:Could not acquire config lock, aborting."
		return
	fi
	_tmpwlan="/tmp/tmpwlan.conf.$$"
	grep -v "^NonProc_WPS_DevicePIN" /tmp/wlan0.conf > "$_tmpwlan"
	echo "NonProc_WPS_DevicePIN = $newPinCode" >> "$_tmpwlan"
	chmod 600 "$_tmpwlan" 2>/dev/null || true
	mv -f "$_tmpwlan" "$CONFIGS_PATH/wlan0.conf"
	cp -p "$CONFIGS_PATH/wlan0.conf" /tmp/wlan0.conf
	chmod 600 /tmp/wlan0.conf 2>/dev/null || true
	if [ "$_pin_locked" = "1" ] && [ -x /bin/config_unlock.sh ]; then
		/bin/config_unlock.sh $$ >/dev/null 2>&1 || true
	fi
	
	# Files will be saved only once in init process, Flag will down by the mtlk_init.sh
	echo 1 > /tmp/NeedSave.txt		
fi

