#!/bin/sh

# config_save.sh: flush and persist the configuration filesystem (/mnt/jffs2) to flash
DIAG_LOG=/bin/diag_log.sh

echo "Saving configuration filesystem"

if ! /bin/config_umount.sh
then
	echo "Configuration filesystem was not saved"
	$DIAG_LOG "config_save: configuration was not written to flash" 2>/dev/null || true
	exit 1
fi

if ! /bin/config_mount.sh
then
	echo "Configuration filesystem was saved but could not be remounted"
	$DIAG_LOG "config_save: flash write succeeded but remount failed" 2>/dev/null || true
	exit 1
fi

if [ -s /mnt/jffs2/wlan0.conf ]; then
	cp -f /mnt/jffs2/wlan0.conf /tmp/wlan0.conf.tmp.$$ 2>/dev/null && \
	chmod 600 /tmp/wlan0.conf.tmp.$$ 2>/dev/null && \
	mv -f /tmp/wlan0.conf.tmp.$$ /tmp/wlan0.conf 2>/dev/null || rm -f /tmp/wlan0.conf.tmp.$$
fi
if [ -s /mnt/jffs2/sys.conf ]; then
	cp -f /mnt/jffs2/sys.conf /tmp/sys.conf.tmp.$$ 2>/dev/null && \
	chmod 600 /tmp/sys.conf.tmp.$$ 2>/dev/null && \
	mv -f /tmp/sys.conf.tmp.$$ /tmp/sys.conf 2>/dev/null || rm -f /tmp/sys.conf.tmp.$$
fi
exit 0
