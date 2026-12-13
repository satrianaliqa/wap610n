#!/bin/sh
# Full ConfigFS (/mnt/jffs2) tar.gz Exporter for Cisco WAP610N
set -f
[ -r /lib/wap610n_conf.sh ] && . /lib/wap610n_conf.sh

ADMIN_PASS=$(wap_admin_pass)

if [ -n "$HTTP_AUTHORIZATION" ]; then
    AUTH_IN=$(printf '%s' "$HTTP_AUTHORIZATION" | sed 's/^[Bb]asic //')
    EXPECTED_AUTH=$(printf '%s' "admin:$ADMIN_PASS" | uuencode -m - 2>/dev/null | sed '1d;$d' | tr -d '\r\n')
    if [ -z "$ADMIN_PASS" ] || [ -z "$EXPECTED_AUTH" ] || [ "$AUTH_IN" != "$EXPECTED_AUTH" ]; then
        printf 'Content-Type: text/plain\r\n\r\nUnauthorized\n'
        exit 0
    fi
elif [ -z "$REMOTE_USER" ] && { [ -z "$SERVER_SOFTWARE" ] || [ -z "$GATEWAY_INTERFACE" ]; }; then
    printf 'Content-Type: text/plain\r\n\r\nUnauthorized\n'
    exit 0
fi

[ -d /mnt/jffs2 ] || { printf 'Content-Type: text/plain\r\n\r\nConfigFS not mounted\n'; exit 0; }

FILES=$(cd /mnt/jffs2 && ls -1 2>/dev/null | grep -v '^lost+found$')
[ -n "$FILES" ] || { printf 'Content-Type: text/plain\r\n\r\nConfigFS empty\n'; exit 0; }

printf 'Content-Type: application/x-gzip\r\n'
printf 'Content-Disposition: attachment; filename="WAP610N_jffs2_backup.tar.gz"\r\n'
printf 'Pragma: no-cache\r\n'
printf 'Cache-Control: no-store\r\n\r\n'
( cd /mnt/jffs2 && tar -czf - $FILES 2>/dev/null )
exit 0
