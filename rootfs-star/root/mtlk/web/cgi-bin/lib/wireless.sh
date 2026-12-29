# Wireless domain POST action handlers for router_ctl.cgi
# Actions: wlan_acl, wlan_rf

handle_wlan_acl() {
    case "$P_MODE" in 0|1|2) ;; *) json_error "Invalid ACL mode (must be 0, 1, or 2)" ;; esac
    acl_list=""
    acl_count=0
    old_ifs="$IFS"
    IFS=' ,
'
    for mac in $P_MACS; do
        [ -z "$mac" ] && continue
        is_mac "$mac" || { IFS="$old_ifs"; json_error "Invalid MAC address: $mac"; }
        acl_count=$((acl_count + 1))
        [ "$acl_count" -gt 32 ] && { IFS="$old_ifs"; json_error "Maximum 32 MAC entries supported"; }
        mac_up=$(printf '%s' "$mac" | tr '[:lower:]' '[:upper:]')
        [ -z "$acl_list" ] && acl_list="$mac_up" || acl_list="$acl_list $mac_up"
    done
    IFS="$old_ifs"

    lock_cfg
    ensure_jffs_conf wlan0.conf
    set_conf_kv "$JFFS/wlan0.conf" AclMode "$P_MODE" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" ACL "$acl_list" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    sync_sys_and_wlan
    unlock_cfg

    set_proc_wlan AclMode "$P_MODE"
    set_proc_wlan ACL "$acl_list"
    trigger_save
    json_header
    echo '{"status":"success"}'
}

handle_wlan_rf() {
    is_uint_range "$P_MAX_CONN" 1 32 || json_error "MaxConnections must be 1..32"
    is_uint_range "$P_BEACON" 20 1000 || json_error "BeaconPeriod must be 20..1000 ms"
    is_uint_range "$P_DTIM" 1 255 || json_error "DTIMPeriod must be 1..255"
    is_uint_range "$P_RTS" 256 2346 || json_error "RTSThreshold must be 256..2346"
    [ "$P_SHORT_PRE" = "1" ] || P_SHORT_PRE="0"
    [ "$P_SHORT_SLOT" = "1" ] || P_SHORT_SLOT="0"
    [ "$P_STBC" = "1" ] || P_STBC="0"
    [ "$P_SHORT_GI" = "1" ] || P_SHORT_GI="0"
    is_uint_range "$P_STA_KA" 5000 600000 || json_error "StaKeepaliveTimeout must be 5000..600000 ms"

    lock_cfg
    ensure_jffs_conf wlan0.conf
    set_conf_kv "$JFFS/wlan0.conf" MaxConnections "$P_MAX_CONN" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" BeaconPeriod "$P_BEACON" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" DTIMPeriod "$P_DTIM" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" RTSThreshold "$P_RTS" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" ShortPreamble "$P_SHORT_PRE" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" ShortSlotTimeOptionEnabled "$P_SHORT_SLOT" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" STBC "$P_STBC" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" ShortCyclicPrefix "$P_SHORT_GI" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" StaKeepaliveTimeout "$P_STA_KA" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    sync_sys_and_wlan
    unlock_cfg

    set_proc_wlan MaxConnections "$P_MAX_CONN"
    set_proc_wlan BeaconPeriod "$P_BEACON"
    set_proc_wlan DTIMPeriod "$P_DTIM"
    set_proc_wlan ShortPreamble "$P_SHORT_PRE"
    set_proc_wlan ShortSlotTimeOptionEnabled "$P_SHORT_SLOT"
    set_proc_wlan STBC "$P_STBC"
    set_proc_wlan ShortCyclicPrefix "$P_SHORT_GI"
    set_proc_wlan StaKeepaliveTimeout "$P_STA_KA"
    /sbin/iwconfig wlan0 rts "$P_RTS" >/dev/null 2>&1 || true
    trigger_save
    json_header
    echo '{"status":"success"}'
}
