# Services domain POST action handlers for router_ctl.cgi
# Actions: qos, ddns, watchdog, wol

handle_qos() {
    [ "$P_ENABLED" = "1" ] || P_ENABLED="0"
    [ -z "$P_DOWN" ] && P_DOWN="0"
    [ -z "$P_UP" ] && P_UP="0"
    is_uint_range "$P_DOWN" 0 100000 || json_error "Download limit must be 0..100000 kbps"
    is_uint_range "$P_UP" 0 100000 || json_error "Upload limit must be 0..100000 kbps"
    lock_cfg
    mkdir -p "$JFFS" 2>/dev/null || true
    printf 'ENABLED=%s\nDOWN_KBPS=%s\nUP_KBPS=%s\n' "$P_ENABLED" "$P_DOWN" "$P_UP" | atomic_write "$JFFS/qos.conf" 600 || { unlock_cfg; json_error "Failed saving QoS configuration"; }
    unlock_cfg
    /bin/router_apply.sh qos >/dev/null 2>&1 || true
    trigger_save
    json_header
    echo '{"status":"success"}'
}

handle_ddns() {
    [ "$P_ENABLED" = "1" ] || P_ENABLED="0"
    case "$P_PROVIDER" in duckdns|noip|dyndns|custom) ;; *) json_error "Unsupported DDNS provider" ;; esac
    [ -n "$P_INTERVAL" ] || P_INTERVAL="600"
    is_uint_range "$P_INTERVAL" 300 86400 || json_error "DDNS interval must be 300..86400s"
    if [ "$P_PROVIDER" != "custom" ] && [ -n "$P_HOSTNAME" ]; then
        is_host "$P_HOSTNAME" || json_error "Invalid DDNS hostname"
    fi
    if [ -n "$P_USERNAME" ]; then
        case "$P_USERNAME" in *[!A-Za-z0-9._:@-]*) json_error "Invalid characters in DDNS username" ;; esac
    fi
    if [ -n "$P_CUSTOM_URL" ]; then
        case "$P_CUSTOM_URL" in
            http://*|https://*)
                case "$P_CUSTOM_URL" in *[!A-Za-z0-9._:/?\&=%~+-]*) json_error "Invalid characters in custom DDNS URL" ;; esac
                ;;
            *) json_error "Custom URL must start with http:// or https://" ;;
        esac
    fi
    # Preserve stored secrets when form submits empty password/token
    [ -z "$P_PASSWORD" ] && P_PASSWORD=$(get_kv_file "$JFFS/ddns.conf" PASSWORD "")
    [ -z "$P_TOKEN" ] && P_TOKEN=$(get_kv_file "$JFFS/ddns.conf" TOKEN "")
    case "$P_TOKEN" in *[!A-Za-z0-9._:-]*) [ -n "$P_TOKEN" ] && json_error "Invalid characters in DDNS token" ;; esac

    lock_cfg
    mkdir -p "$JFFS" 2>/dev/null || true
    {
        printf 'ENABLED=%s\n' "$P_ENABLED"
        printf 'PROVIDER=%s\n' "$P_PROVIDER"
        printf 'HOSTNAME=%s\n' "$P_HOSTNAME"
        printf 'USERNAME=%s\n' "$P_USERNAME"
        printf 'PASSWORD=%s\n' "$P_PASSWORD"
        printf 'TOKEN=%s\n' "$P_TOKEN"
        printf 'CUSTOM_URL=%s\n' "$P_CUSTOM_URL"
        printf 'INTERVAL=%s\n' "$P_INTERVAL"
    } | atomic_write "$JFFS/ddns.conf" 600 || { unlock_cfg; json_error "Failed saving DDNS configuration"; }
    unlock_cfg
    /bin/router_apply.sh ddns >/dev/null 2>&1 || true
    if [ "$P_TEST_NOW" = "1" ] && [ -x /bin/ddns_updater.sh ]; then
        /bin/ddns_updater.sh --once >/dev/null 2>&1 || true
    fi
    trigger_save
    dd_st=$(cat /tmp/ddns.status 2>/dev/null || echo "")
    json_header
    printf '{"status":"success","ddns_status":"%s"}\n' "$(printf '%s' "$dd_st" | json_esc)"
}

handle_watchdog() {
    [ "$P_ENABLED" = "1" ] || P_ENABLED="0"
    [ -z "$P_TARGET" ] && P_TARGET="1.1.1.1"
    is_host "$P_TARGET" || json_error "Invalid watchdog target host or IPv4"
    is_uint_range "$P_INTERVAL" 30 3600 || json_error "Interval must be 30..3600s"
    is_uint_range "$P_MAX_FAIL" 2 20 || json_error "Max failures must be 2..20"
    [ "$P_ACT_MODE" = "reboot" ] || P_ACT_MODE="recover"
    lock_cfg
    mkdir -p "$JFFS" 2>/dev/null || true
    printf 'ENABLED=%s\nTARGET=%s\nINTERVAL=%s\nMAX_FAIL=%s\nACTION=%s\n' \
        "$P_ENABLED" "$P_TARGET" "$P_INTERVAL" "$P_MAX_FAIL" "$P_ACT_MODE" | atomic_write "$JFFS/watchdog.conf" 600 || { unlock_cfg; json_error "Failed saving watchdog configuration"; }
    unlock_cfg
    /bin/router_apply.sh watchdog >/dev/null 2>&1 || true
    trigger_save
    json_header
    echo '{"status":"success"}'
}

handle_wol() {
    is_mac "$P_MAC" || json_error "Invalid target MAC address"
    [ -x /usr/bin/ether-wake ] || json_error "ether-wake applet unavailable"
    /usr/bin/ether-wake -i br0 -b "$P_MAC" >/dev/null 2>&1 || json_error "Failed sending Wake-on-LAN packet"
    json_header
    echo '{"status":"success"}'
}
