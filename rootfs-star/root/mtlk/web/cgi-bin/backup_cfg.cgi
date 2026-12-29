#!/bin/sh
# Full ConfigFS (/mnt/jffs2) tar.gz Exporter for Cisco WAP610N
set -f
[ -r /lib/wap610n_conf.sh ] && . /lib/wap610n_conf.sh

if [ -n "$HTTP_AUTHORIZATION" ]; then
    ADMIN_USER=$(wap_admin_user)
    ADMIN_PASS=$(wap_admin_pass)
    AUTH_IN=$(printf '%s' "$HTTP_AUTHORIZATION" | sed 's/^[Bb]asic //')
    EXPECTED_AUTH=$(printf '%s' "${ADMIN_USER}:$ADMIN_PASS" | uuencode -m - 2>/dev/null | sed '1d;$d' | tr -d '\r\n')
    if [ -z "$ADMIN_PASS" ] || [ -z "$EXPECTED_AUTH" ] || [ "$AUTH_IN" != "$EXPECTED_AUTH" ]; then
        printf 'Status: 401 Unauthorized\r\nContent-Type: text/plain\r\n\r\nUnauthorized\n'
        exit 0
    fi
elif [ -z "$REMOTE_USER" ]; then
    printf 'Status: 401 Unauthorized\r\nContent-Type: text/plain\r\n\r\nUnauthorized\n'
    exit 0
fi

[ -d /mnt/jffs2 ] || { printf 'Content-Type: text/plain\r\n\r\nConfigFS not mounted\n'; exit 0; }

LOCKED=0
TMP_TAR="/tmp/cfg_bak.$$.tar.gz"
TMP_LIST="/tmp/cfg_bak.$$.list"
unlock_bak() {
    rm -f "$TMP_TAR" "$TMP_LIST" 2>/dev/null || true
    if [ "$LOCKED" = "1" ] && [ -x /bin/config_unlock.sh ]; then
        /bin/config_unlock.sh $$ >/dev/null 2>&1 || true
        LOCKED=0
    fi
}
trap 'unlock_bak' 0
trap 'exit 130' 1 2 15

if [ -x /bin/config_lock.sh ]; then
    if /bin/config_lock.sh $$ >/dev/null 2>&1; then
        LOCKED=1
    else
        printf 'Status: 503 Service Unavailable\r\nContent-Type: text/plain\r\n\r\nConfigFS busy, please retry\n'
        exit 0
    fi
fi

( cd /mnt/jffs2 && ls -1 2>/dev/null | grep -vE '^(lost\+found|.*\.tmp\.[0-9]+)$' ) > "$TMP_LIST"
[ -s "$TMP_LIST" ] || { printf 'Content-Type: text/plain\r\n\r\nConfigFS empty\n'; exit 0; }
if ! ( cd /mnt/jffs2 && tar -czf "$TMP_TAR" -T "$TMP_LIST" 2>/dev/null ); then
    printf 'Status: 500 Internal Server Error\r\nContent-Type: text/plain\r\n\r\nBackup archive failed\n'
    exit 0
fi
rm -f "$TMP_LIST" 2>/dev/null || true
unlock_bak

printf 'Content-Type: application/x-gzip\r\n'
printf 'Content-Disposition: attachment; filename="WAP610N_jffs2_backup.tar.gz"\r\n'
printf 'Pragma: no-cache\r\n'
printf 'Cache-Control: no-store\r\n\r\n'
cat "$TMP_TAR" 2>/dev/null
rm -f "$TMP_TAR" 2>/dev/null || true
exit 0
