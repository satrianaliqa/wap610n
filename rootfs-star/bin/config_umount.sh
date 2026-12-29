#!/bin/sh

# umount_config.sh
#
# Flushes the configuration filesystem (/mnt/jffs2 backed by /tmp/fs.img)
# and saves it to /dev/mtdblock4 without unmounting /mnt/jffs2.

CONFIG_BLOCK=/dev/mtdblock4
CONFIG_FILE=/tmp/fs.img
CONFIG_GZ=${CONFIG_FILE}.gz
CONFIG_MNT=/mnt/jffs2
CONFIG_MAX_SIZE=131072
CONFIG_HASH_FILE=/tmp/.config_saved.hash
DIAG_LOG=/bin/diag_log.sh
ERR_FLAG=/tmp/config_save.err

calc_config_hash() {
	_h=$(find "$CONFIG_MNT" -path "$CONFIG_MNT/lost+found" -prune -o \( -type f -o -type l \) -print 2>/dev/null | sort | while IFS= read -r f; do
		if [ -L "$f" ]; then
			printf 'L %s -> %s\n' "$f" "$(readlink "$f" 2>/dev/null)"
		else
			md5sum "$f" 2>/dev/null
		fi
	done | md5sum 2>/dev/null | awk '{print $1}')
	[ "$_h" = "d41d8cd98f00b204e9800998ecf8427e" ] && _h=""
	printf '%s' "$_h"
}

save_fail() {
	printf '%s\n' "$1" > "$ERR_FLAG" 2>/dev/null || true
	$DIAG_LOG "$1" 2>/dev/null || true
}

# Obtain config lock to serialize all flash/loopback config operations
config_lock.sh $$
if [ $? -ne 0 ]
then
	echo " ($$) config_umount: Could not obtain config lock!"
	$DIAG_LOG "config_umount: could not obtain configuration lock" 2>/dev/null || true
	logger -t $$ "config_umount: Could not obtain config lock!"
	exit 1
fi

REMOUNTED_RO=0

cleanup_and_unlock() {
	if [ "$REMOUNTED_RO" -eq 1 ]; then
		mount -o remount,rw "$CONFIG_MNT" 2>/dev/null || true
		REMOUNTED_RO=0
	fi
	rm -f "$CONFIG_GZ" 2>/dev/null
	config_unlock.sh $$ >/dev/null 2>&1 || true
}
trap 'cleanup_and_unlock' 0
trap 'exit 130' 1 2 15

if [ ! -f "$CONFIG_FILE" ]
then
	echo " ($$) config_umount: $CONFIG_FILE does not exist!"
	save_fail "config_umount: configuration image is missing"
	exit 1
fi

# Flush dirty pages of the loopback mount into /tmp/fs.img without unmounting /mnt/jffs2
# so concurrent readers (/mnt/jffs2/wlan0.conf, /mnt/jffs2/sys.conf) never see an empty mountpoint.
sync
if ! grep -q " $CONFIG_MNT " /proc/mounts 2>/dev/null
then
	echo " ($$) config_umount: $CONFIG_MNT is not mounted; aborting flash write"
	save_fail "config_umount: $CONFIG_MNT not mounted; aborting flash write"
	exit 1
fi
if true
then
	if [ ! -s "$CONFIG_MNT/wlan0.conf" ] || [ ! -s "$CONFIG_MNT/sys.conf" ]; then
		echo " ($$) config_umount: critical config missing or empty in $CONFIG_MNT; aborting flash write"
		save_fail "config_umount: missing or empty wlan0.conf/sys.conf; aborting flash write"
		exit 1
	fi
	SYS_ADDED=0
	for key in SSH_Enabled Telnet_Enabled WirelessMgmtEnabled UPnP_Enabled SSHJ_Enabled SSHJ_User SSHJ_Host; do
		if ! awk -v k="$key" '$0 ~ "^[ \t]*" k "[ \t]*=" { f=1; exit } END { exit !f }' "$CONFIG_MNT/sys.conf" 2>/dev/null; then
			val=""
			found=0
			if [ -f /tmp/sys.conf ]; then
				val=$(awk -v k="$key" '
					$0 ~ "^[ \t]*" k "[ \t]*=" {
						idx = index($0, "=")
						v = substr($0, idx + 1)
						sub(/^[ \t]+/, "", v)
						sub(/[ \t\r]+$/, "", v)
						last = v
						f = 1
					}
					END {
						if (!f) exit 1
						print last
					}
				' /tmp/sys.conf 2>/dev/null) && found=1
			fi
			if [ "$found" = "0" ]; then
				case "$key" in
					UPnP_Enabled|SSHJ_Enabled) val="0" ;;
					SSHJ_User) val="" ;;
					SSHJ_Host) val="wap610n" ;;
					*) val="1" ;;
				esac
			fi
			echo "${key} = ${val}" >> "$CONFIG_MNT/sys.conf" 2>/dev/null || true
			SYS_ADDED=1
		fi
	done
	if [ "$SYS_ADDED" = "1" ]; then
		cp -f "$CONFIG_MNT/sys.conf" /tmp/sys.conf.tmp.$$ 2>/dev/null && \
		chmod 600 /tmp/sys.conf.tmp.$$ 2>/dev/null && \
		mv -f /tmp/sys.conf.tmp.$$ /tmp/sys.conf 2>/dev/null || rm -f /tmp/sys.conf.tmp.$$
	fi

	RO_TRY=0
	while ! mount -o remount,ro "$CONFIG_MNT" 2>/dev/null; do
		RO_TRY=$((RO_TRY + 1))
		if [ "$RO_TRY" -ge 5 ]; then
			echo " ($$) Failed remounting $CONFIG_MNT read-only before flash save"
			save_fail "config_umount: remount ro failed; aborting flash write"
			exit 1
		fi
		sleep 1
		sync
	done
	REMOUNTED_RO=1
	sync

	CUR_HASH=$(calc_config_hash)
	if [ -n "$CUR_HASH" ] && [ -f "$CONFIG_HASH_FILE" ]; then
		PREV_HASH=$(cat "$CONFIG_HASH_FILE" 2>/dev/null)
		if [ "$CUR_HASH" = "$PREV_HASH" ]; then
			rm -f "$ERR_FLAG" 2>/dev/null || true
			echo " ($$) Configuration unchanged; skipping NOR flash write"
			exit 0
		fi
	fi
fi

rm -f "$CONFIG_GZ" 2>/dev/null
if ! gzip -c "$CONFIG_FILE" > "$CONFIG_GZ"
then
	echo " ($$) Failed compressing configuration filesystem"
	save_fail "config_umount: failed compressing configuration filesystem"
	logger -t $$ "Failed compressing configuration filesystem"
	exit 1
fi

if [ "$REMOUNTED_RO" -eq 1 ]
then
	mount -o remount,rw "$CONFIG_MNT" 2>/dev/null || true
	REMOUNTED_RO=0
fi

# Never start an erase/write cycle with an empty/invalid or oversized image (>128 KB).
CONFIG_SIZE=`wc -c < "$CONFIG_GZ" 2>/dev/null | tr -d ' \t\r\n'`
case "$CONFIG_SIZE" in
	''|0|*[!0-9]*)
		echo " ($$) Invalid compressed configuration size: '$CONFIG_SIZE'"
		save_fail "config_umount: invalid compressed configuration size"
		logger -t $$ "Invalid compressed configuration size: $CONFIG_SIZE"
		exit 1
		;;
esac
if [ "$CONFIG_SIZE" -gt "$CONFIG_MAX_SIZE" ]
then
	echo " ($$) Configuration image is too large: $CONFIG_SIZE bytes (max $CONFIG_MAX_SIZE)"
	save_fail "config_umount: configuration image exceeds 128 KB flash limit ($CONFIG_SIZE B)"
	logger -t $$ "Configuration image is too large: $CONFIG_SIZE bytes"
	exit 1
fi

# Skip NOR flash erase/write if /dev/mtdblock4 already contains the exact compressed image
if simpdiff -s "$CONFIG_GZ" "$CONFIG_BLOCK" >/dev/null 2>&1
then
	[ -n "$CUR_HASH" ] && printf '%s\n' "$CUR_HASH" > "$CONFIG_HASH_FILE" 2>/dev/null || true
	rm -f "$ERR_FLAG" 2>/dev/null || true
	echo " ($$) Configuration on flash is already up to date"
	exit 0
fi

echo " ($$) Saving configuration filesystem to flash"
if ! cp "$CONFIG_GZ" "$CONFIG_BLOCK"
then
	echo " ($$) Failed writing configuration filesystem to flash"
	save_fail "config_umount: failed writing configuration filesystem to MTD4"
	logger -t $$ "Failed writing configuration filesystem to flash"
	exit 1
fi
sync

# Validate image integrity - binary diff of tmp gzip file and flash
CP_RETRY_COUNT=0
simpdiff -s "$CONFIG_GZ" "$CONFIG_BLOCK"
while [ $? -gt 0 ]
do
	CP_RETRY_COUNT=`expr $CP_RETRY_COUNT + 1`
	if [ $CP_RETRY_COUNT -gt 5 ]
	then
		echo " ($$) Failed copying configuration filesystem to flash!"
		save_fail "config_umount: flash verification failed after retries"
		logger -t $$ "Failed copying configuration filesystem to flash!"
		exit 1
	fi

	if ! cp "$CONFIG_GZ" "$CONFIG_BLOCK"
	then
		echo " ($$) Retry failed writing configuration filesystem to flash"
		save_fail "config_umount: retry failed writing configuration filesystem to MTD4"
		logger -t $$ "Retry failed writing configuration filesystem to flash"
		exit 1
	fi
	sync
	simpdiff -s "$CONFIG_GZ" "$CONFIG_BLOCK"
done

[ -n "$CUR_HASH" ] && printf '%s\n' "$CUR_HASH" > "$CONFIG_HASH_FILE" 2>/dev/null || true
rm -f "$ERR_FLAG" 2>/dev/null || true
echo " ($$) Configuration saved (in $CP_RETRY_COUNT retry attempts)"
exit 0
