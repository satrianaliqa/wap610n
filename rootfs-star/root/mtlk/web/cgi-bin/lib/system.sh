# System domain POST action handlers for router_ctl.cgi
# Actions: tz, timesync, led, ssh_keys, rc_local

handle_tz() {
    is_tz "$P_TZ" || json_error "Invalid POSIX TZ string"
    lock_cfg
    mkdir -p "$JFFS" 2>/dev/null || true
    printf '%s\n' "$P_TZ" | atomic_write "$JFFS/tz.conf" 644 || { unlock_cfg; json_error "Failed saving timezone configuration"; }
    unlock_cfg
    /bin/router_apply.sh tz >/dev/null 2>&1 || true
    trigger_save
    now_str=$(date '+%Y-%m-%d %H:%M:%S %Z' 2>/dev/null || date 2>/dev/null || echo "")
    json_header
    printf '{"status":"success","now":"%s"}\n' "$(printf '%s' "$now_str" | json_esc)"
}

handle_timesync() {
    ok=0
    if [ -x /bin/timesync.sh ]; then
        /bin/timesync.sh --once >/dev/null 2>&1 && ok=1 || ok=0
    fi
    now_str=$(date '+%Y-%m-%d %H:%M:%S %Z' 2>/dev/null || date 2>/dev/null || echo "")
    ts_log=$(cat /tmp/timesync.log 2>/dev/null || echo "")
    json_header
    printf '{"status":"success","synced":%s,"now":"%s","timesync_log":"%s"}\n' \
        "$ok" "$(printf '%s' "$now_str" | json_esc)" "$(printf '%s' "$ts_log" | json_esc)"
}

handle_led() {
    [ "$P_NIGHT" = "1" ] || P_NIGHT="0"
    lock_cfg
    mkdir -p "$JFFS" 2>/dev/null || true
    printf 'NIGHT_MODE=%s\n' "$P_NIGHT" | atomic_write "$JFFS/led.conf" 600 || { unlock_cfg; json_error "Failed saving LED configuration"; }
    unlock_cfg
    /bin/router_apply.sh led >/dev/null 2>&1 || true
    trigger_save
    json_header
    echo '{"status":"success"}'
}

handle_ssh_keys() {
    [ ${#P_SSH_KEYS} -le 4096 ] || json_error "Authorized keys exceeds 4096 bytes"
    tmp_ak="/tmp/authkeys.stage.$$"
    : > "$tmp_ak"
    old_ifs="$IFS"
    IFS='
'
    for line in $P_SSH_KEYS; do
        line=$(wap_trim_ws "$line")
        [ -z "$line" ] && continue
        case "$line" in
            \#*) printf '%s\n' "$line" >> "$tmp_ak" ;;
            ssh-ed25519\ *|ssh-rsa\ *|ecdsa-sha2-*\ *|sk-*\ *) printf '%s\n' "$line" >> "$tmp_ak" ;;
            *) rm -f "$tmp_ak"; IFS="$old_ifs"; json_error "Unsupported SSH key type line" ;;
        esac
    done
    IFS="$old_ifs"
    lock_cfg
    mkdir -p "$JFFS/dropbear" /root/.ssh 2>/dev/null || true
    chmod 700 "$JFFS/dropbear" /root /root/.ssh 2>/dev/null || true
    cp -f "$tmp_ak" /root/.ssh/authorized_keys 2>/dev/null || true
    chmod 600 /root/.ssh/authorized_keys 2>/dev/null || true
    chmod 600 "$tmp_ak" 2>/dev/null || true
    if ! mv -f "$tmp_ak" "$JFFS/dropbear/authorized_keys" 2>/dev/null; then
        rm -f "$tmp_ak"
        unlock_cfg
        json_error "Failed saving SSH authorized keys"
    fi
    unlock_cfg
    trigger_save
    json_header
    echo '{"status":"success"}'
}

handle_rc_local() {
    [ ${#P_RC_LOCAL} -le 4096 ] || json_error "Startup script exceeds 4096 bytes"
    trimmed=$(printf '%s' "$P_RC_LOCAL" | tr -d " ${_WAP_TAB}\r\n")
    lock_cfg
    mkdir -p "$JFFS" 2>/dev/null || true
    if [ -z "$trimmed" ]; then
        rm -f "$JFFS/rc.local" 2>/dev/null || true
    else
        first_line=$(printf '%s\n' "$P_RC_LOCAL" | head -n 1)
        case "$first_line" in
            \#!*) printf '%s\n' "$P_RC_LOCAL" | atomic_write "$JFFS/rc.local" 755 || { unlock_cfg; json_error "Failed saving startup script"; } ;;
            *) { echo "#!/bin/sh"; printf '%s\n' "$P_RC_LOCAL"; } | atomic_write "$JFFS/rc.local" 755 || { unlock_cfg; json_error "Failed saving startup script"; } ;;
        esac
    fi
    unlock_cfg
    trigger_save
    json_header
    echo '{"status":"success"}'
}
