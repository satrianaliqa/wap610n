# Network domain POST action handlers for router_ctl.cgi
# Actions: opmode, quick_setup, router_mode, wan_action, firewall, dhcp_action, dhcp_server, routes, vlan

handle_opmode() {
    [ "$P_NET_TYPE" = "0" ] || [ "$P_NET_TYPE" = "2" ] || json_error "Invalid network_type (must be 0 or 2)"
    case "$P_BR_MODE" in 2|3|4) ;; *) json_error "Invalid bridge_mode (must be 2, 3, or 4)" ;; esac
    [ -z "$P_LOOP" ] && P_LOOP="0"
    [ "$P_LOOP" = "0" ] || [ "$P_LOOP" = "1" ] || json_error "Invalid loop_breaking value"
    if [ -n "$P_MAC_CLONE" ] && [ "$P_MAC_CLONE" != "0" ]; then
        is_mac "$P_MAC_CLONE" || json_error "Invalid cloned MAC address"
    else
        P_MAC_CLONE="0"
    fi
    cur_nt=$(get_conf wlan0.conf network_type 2)
    lock_cfg
    ensure_jffs_conf sys.conf
    ensure_jffs_conf wlan0.conf
    set_conf_kv "$JFFS/sys.conf" BridgeMode "$P_BR_MODE" || { unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/sys.conf" MacCloningAddr "$P_MAC_CLONE" || { unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/sys.conf" LoopBreakingEnabled "$P_LOOP" || { unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" network_type "$P_NET_TYPE" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" BridgeMode "$P_BR_MODE" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" LoopBreakingEnabled "$P_LOOP" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    sync_sys_and_wlan
    unlock_cfg
    need_reboot=0
    [ "$P_NET_TYPE" != "$cur_nt" ] && need_reboot=1
    rm_cur=$(get_kv_file "$JFFS/router.conf" ROUTER_MODE bridge)
    if [ "$rm_cur" = "bridge" ] && [ "$P_NET_TYPE" = "0" ]; then
        set_conf_kv "$JFFS/sys.conf" DHCPDEnabled "0" || true
        set_conf_kv "$JFFS/wlan0.conf" DHCPDEnabled "0" || true
    fi
    iw_bm="$P_BR_MODE"
    [ "$iw_bm" = "4" ] && iw_bm="0"
    [ "$need_reboot" = "0" ] && iwpriv wlan0 s_BridgeMode "$iw_bm" >/dev/null 2>&1 || true
    if [ "$need_reboot" = "1" ] && [ "$P_REBOOT" = "1" ]; then
        [ -x /bin/config_save.sh ] && /bin/config_save.sh >/dev/null 2>&1 || true
        ( sleep 2; sync; /sbin/reboot ) </dev/null >/dev/null 2>&1 &
    else
        trigger_save
    fi
    json_header
    printf '{"status":"success","reboot":%s}\n' "$need_reboot"
}

handle_quick_setup() {
    [ "$P_NET_TYPE" = "0" ] || [ "$P_NET_TYPE" = "2" ] || json_error "Invalid operation mode"
    case "$P_BR_MODE" in 2|3|4) ;; *) P_BR_MODE="4" ;; esac
    [ "$P_BAND" = "0" ] || [ "$P_BAND" = "1" ] || json_error "Invalid frequency band"
    [ -n "$P_ESSID" ] && [ ${#P_ESSID} -le 32 ] || json_error "SSID must be 1-32 characters"
    case "$P_ESSID" in *\"*|*\`*|*\$*|*\\*) json_error "SSID contains unsupported shell quote characters" ;; esac
    [ "$P_SEC" = "1" ] || [ "$P_SEC" = "3" ] || [ "$P_SEC" = "3m" ] || [ "$P_SEC" = "keep" ] || json_error "Quick Setup supports Open (1), WPA2-AES (3), WPA/WPA2 Mixed (3m), or keep"
    if [ "$P_SEC" = "3" ] || [ "$P_SEC" = "3m" ]; then
        [ ${#P_PSK} -ge 8 ] && [ ${#P_PSK} -le 64 ] || json_error "Passphrase must be 8-64 characters"
    fi
    if [ -n "$P_BSSID" ]; then
        is_mac "$P_BSSID" || json_error "Invalid BSSID MAC address"
        P_BSSID=$(printf '%s' "$P_BSSID" | tr '[:lower:]' '[:upper:]')
    fi
    if [ -n "$P_MAC_CLONE" ] && [ "$P_MAC_CLONE" != "0" ]; then
        is_mac "$P_MAC_CLONE" || json_error "Invalid cloned MAC address"
        P_MAC_CLONE=$(printf '%s' "$P_MAC_CLONE" | tr '[:lower:]' '[:upper:]')
    else
        P_MAC_CLONE="0"
    fi
    [ -n "$P_WD1" ] && { is_ipv4 "$P_WD1" || json_error "Invalid WAN DNS 1"; }
    [ -n "$P_WD2" ] && { is_ipv4 "$P_WD2" || json_error "Invalid WAN DNS 2"; }
    [ "$P_IPCFG" = "0" ] || [ "$P_IPCFG" = "1" ] || json_error "Invalid IP config method"
    [ -n "$P_RMODE" ] || P_RMODE="bridge"
    case "$P_RMODE" in bridge|router|wisp) ;; *) json_error "Invalid router_mode" ;; esac
    if [ "$P_RMODE" != "bridge" ]; then
        P_IPCFG="1"
        P_BR_MODE="4"
        [ "$P_RMODE" = "wisp" ] && P_NET_TYPE="0" || P_NET_TYPE="2"
        [ "$P_WPROTO" = "static" ] || P_WPROTO="dhcp"
        if [ "$P_WPROTO" = "static" ]; then
            is_ipv4 "$P_WIP" || json_error "Invalid WAN IPv4"
            is_netmask "$P_WMASK" || json_error "Invalid WAN Subnet Mask"
            [ -n "$P_WGW" ] && { is_ipv4 "$P_WGW" || json_error "Invalid WAN Gateway"; }
            [ "$P_WIP" = "$P_IP" ] && json_error "WAN IPv4 cannot equal LAN IPv4"
        fi
    fi
    if [ "$P_IPCFG" = "1" ]; then
        is_ipv4 "$P_IP" || json_error "Invalid Bridge IPv4 address"
        is_netmask "$P_SUBNET" || json_error "Invalid Subnet Mask"
        [ -n "$P_GW" ] && { is_ipv4 "$P_GW" || json_error "Invalid Gateway IPv4"; }
    fi
    [ "$P_ENABLED" = "1" ] || P_ENABLED="0"
    [ "$P_IPCFG" = "0" ] && P_ENABLED="0"
    if [ "$P_RMODE" = "bridge" ] && [ "$P_NET_TYPE" = "0" ]; then
        P_ENABLED="0"
    fi

    cur_nt=$(get_conf wlan0.conf network_type 2)
    cur_band=$(get_conf wlan0.conf FrequencyBand 1)
    cur_ip=$(get_conf sys.conf ip_lan 192.168.1.1)
    cur_rmode=$(get_kv_file "$JFFS/router.conf" ROUTER_MODE bridge)
    net_mode="23"
    [ "$P_BAND" = "0" ] && net_mode="14"

    cur_mtu=$(get_kv_file "$JFFS/router.conf" WAN_MTU 1500)
    cur_wd1=$(get_kv_file "$JFFS/router.conf" WAN_DNS1 1.1.1.1)
    cur_wd2=$(get_kv_file "$JFFS/router.conf" WAN_DNS2 8.8.8.8)
    cur_spi=$(get_kv_file "$JFFS/router.conf" SPI 1)
    cur_ping=$(get_kv_file "$JFFS/router.conf" WAN_PING 0)
    cur_mgmt=$(get_kv_file "$JFFS/router.conf" WAN_MGMT 0)
    cur_ssh=$(get_kv_file "$JFFS/router.conf" WAN_SSH 0)
    cur_mss=$(get_kv_file "$JFFS/router.conf" TCPMSS 1)
    cur_dmz=$(get_kv_file "$JFFS/router.conf" DMZ_IP "")
    [ -n "$P_WD1" ] || P_WD1="$cur_wd1"
    [ -n "$P_WD2" ] || P_WD2="$cur_wd2"

    lock_cfg
    write_router_conf "$P_RMODE" "${P_WPROTO:-dhcp}" "$P_WIP" "${P_WMASK:-255.255.255.0}" "$P_WGW" "$P_WD1" "$P_WD2" "$cur_mtu" "$cur_spi" "$cur_ping" "$cur_mgmt" "$cur_ssh" "$cur_mss" "$cur_dmz" || { unlock_cfg; json_error "Failed saving router configuration"; }
    ensure_jffs_conf sys.conf
    ensure_jffs_conf wlan0.conf
    set_conf_kv "$JFFS/sys.conf" BridgeMode "$P_BR_MODE" || { unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/sys.conf" MacCloningAddr "$P_MAC_CLONE" || { unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/sys.conf" ip_config_method "$P_IPCFG" || { unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/sys.conf" DHCPDEnabled "$P_ENABLED" || { unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" network_type "$P_NET_TYPE" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" BridgeMode "$P_BR_MODE" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" ip_config_method "$P_IPCFG" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" DHCPDEnabled "$P_ENABLED" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" FrequencyBand "$P_BAND" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" NetworkMode "$net_mode" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" NonProc_ESSID "$P_ESSID" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" Wildcard_ESSID "$P_ESSID" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    if [ "$P_NET_TYPE" = "0" ]; then
        set_conf_kv "$JFFS/wlan0.conf" Channel "0" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
        set_conf_kv "$JFFS/wlan0.conf" BSSID "$P_BSSID" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    elif [ "$P_BAND" != "$cur_band" ]; then
        set_conf_kv "$JFFS/wlan0.conf" Channel "0" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    fi
    if [ "$P_SEC" != "keep" ]; then
        if [ "$P_SEC" = "3m" ]; then
            set_conf_kv "$JFFS/wlan0.conf" NonProcSecurityMode "3" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
            set_conf_kv "$JFFS/wlan0.conf" NonProc_WPA_Personal_Mode "3" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
            set_conf_kv "$JFFS/wlan0.conf" NonProc_WPA_Personal_Encapsulation "2" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
            set_conf_kv "$JFFS/wlan0.conf" NonProc_WPA_Personal_PSK "$P_PSK" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
        else
            set_conf_kv "$JFFS/wlan0.conf" NonProcSecurityMode "$P_SEC" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
            if [ "$P_SEC" = "3" ]; then
                set_conf_kv "$JFFS/wlan0.conf" NonProc_WPA_Personal_Mode "2" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
                set_conf_kv "$JFFS/wlan0.conf" NonProc_WPA_Personal_Encapsulation "1" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
                set_conf_kv "$JFFS/wlan0.conf" NonProc_WPA_Personal_PSK "$P_PSK" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
            fi
        fi
    fi
    set_conf_kv "$JFFS/wlan0.conf" unconfigured "0" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" forceWlanDisconnect "0" || { unlock_cfg; json_error "Failed saving wlan0.conf"; }
    if [ "$P_IPCFG" = "1" ]; then
        set_conf_kv "$JFFS/sys.conf" ip_lan "$P_IP"
        set_conf_kv "$JFFS/sys.conf" subnet_lan "$P_SUBNET"
        set_conf_kv "$JFFS/wlan0.conf" ip_lan "$P_IP"
        set_conf_kv "$JFFS/wlan0.conf" subnet_lan "$P_SUBNET"
        if [ "$P_RMODE" != "bridge" ]; then
            set_conf_kv "$JFFS/sys.conf" default_gw "$P_IP"
            set_conf_kv "$JFFS/wlan0.conf" default_gw "$P_IP"
        elif [ -n "$P_GW" ]; then
            set_conf_kv "$JFFS/sys.conf" default_gw "$P_GW"
            set_conf_kv "$JFFS/wlan0.conf" default_gw "$P_GW"
        else
            set_conf_kv "$JFFS/sys.conf" default_gw "0.0.0.0"
            set_conf_kv "$JFFS/wlan0.conf" default_gw "0.0.0.0"
        fi
        # Auto-sync udhcpd pool if LAN subnet prefix or mask changed
        lan_pfx="${P_IP%.*}"
        lan_last="${P_IP##*.}"
        cur_ds=$(get_conf sys.conf DHCPDStartAddress "")
        cur_de=$(get_conf sys.conf DHCPDEndAddress "")
        cur_dm=$(get_conf sys.conf DHCPDSubnet "")
        if [ "$P_IP" != "$cur_ip" ] || [ "${cur_ds%.*}" != "$lan_pfx" ] || [ "${cur_de%.*}" != "$lan_pfx" ] || [ "$cur_dm" != "$P_SUBNET" ]; then
            if [ "$lan_last" -ge 100 ] 2>/dev/null && [ "$lan_last" -le 200 ] 2>/dev/null; then
                new_ds="${lan_pfx}.10"
                new_de="${lan_pfx}.90"
            else
                new_ds="${lan_pfx}.100"
                new_de="${lan_pfx}.200"
            fi
            set_conf_kv "$JFFS/sys.conf" DHCPDStartAddress "$new_ds"
            set_conf_kv "$JFFS/sys.conf" DHCPDEndAddress "$new_de"
            set_conf_kv "$JFFS/sys.conf" DHCPDSubnet "$P_SUBNET"
            set_conf_kv "$JFFS/sys.conf" DHCPDWINS "$P_IP"
        fi
    fi
    sync_sys_and_wlan
    unlock_cfg

    need_reboot=0
    [ "$P_NET_TYPE" != "$cur_nt" ] && need_reboot=1
    [ "$P_BAND" != "$cur_band" ] && need_reboot=1
    if [ "$P_RMODE" = "wisp" ] && [ "$cur_rmode" != "wisp" ]; then
        need_reboot=1
    elif [ "$cur_rmode" = "wisp" ] && [ "$P_RMODE" != "wisp" ]; then
        need_reboot=1
    fi
    if [ "$need_reboot" = "1" ]; then
        # Pre-generate wpa_supplicant0.conf / hostapd0.conf before persisting to NOR flash
        [ -x /root/mtlk/web/init_security.sh ] && /root/mtlk/web/init_security.sh Set_security_only >/dev/null 2>&1 || true
        [ -x /bin/config_save.sh ] && /bin/config_save.sh >/dev/null 2>&1 || true
        ( sleep 2; sync; /sbin/reboot ) </dev/null >/dev/null 2>&1 &
    else
        (
            sleep 1
            if [ "$P_IPCFG" = "0" ]; then
                killall udhcpd udhcpc 2>/dev/null || true
                /etc/udhcpc/dhcp.tcl startup >/dev/null 2>&1 &
            else
                killall udhcpc 2>/dev/null || true
                ifconfig br0 "$P_IP" netmask "$P_SUBNET" 2>/dev/null || true
                if [ -n "$P_GW" ] && [ "$P_GW" != "$P_IP" ] && [ "$P_GW" != "0.0.0.0" ]; then
                    _ri=0
                    while [ "$_ri" -lt 16 ] && route del default >/dev/null 2>&1; do _ri=$((_ri + 1)); done
                    route add default gw "$P_GW" dev br0 >/dev/null 2>&1 || true
                fi
                /bin/router_apply.sh dhcp >/dev/null 2>&1 || true
            fi
            iwpriv wlan0 sNetworkMode "$net_mode" >/dev/null 2>&1 || true
            iw_bm="$P_BR_MODE"; [ "$iw_bm" = "4" ] && iw_bm="0"
            iwpriv wlan0 s_BridgeMode "$iw_bm" >/dev/null 2>&1 || true
            [ -x /root/mtlk/web/init_security.sh ] && /root/mtlk/web/init_security.sh reactivate >/dev/null 2>&1 || true
            /bin/router_apply.sh router >/dev/null 2>&1 || true
            [ -x /bin/config_save.sh ] && /bin/config_save.sh >/dev/null 2>&1 || true
        ) </dev/null >/dev/null 2>&1 &
    fi
    json_header
    printf '{"status":"success","reboot":%s,"ip":"%s"}\n' "$need_reboot" "$(printf '%s' "$P_IP" | json_esc)"
}

handle_router_mode() {
    case "$P_MODE" in bridge|router|wisp) ;; *) json_error "Invalid router mode (bridge|router|wisp)" ;; esac
    [ "$P_WPROTO" = "static" ] || P_WPROTO="dhcp"
    [ -z "$P_WMASK" ] && P_WMASK="255.255.255.0"
    [ -z "$P_WMTU" ] && P_WMTU="1500"
    is_uint_range "$P_WMTU" 576 1500 || json_error "WAN MTU must be 576..1500"
    if [ "$P_WPROTO" = "static" ] && [ "$P_MODE" != "bridge" ]; then
        is_ipv4 "$P_WIP" || json_error "Invalid static WAN IPv4"
        is_netmask "$P_WMASK" || json_error "Invalid WAN Subnet Mask"
        [ -n "$P_WGW" ] && { is_ipv4 "$P_WGW" || json_error "Invalid WAN Gateway"; }
    fi
    [ -n "$P_WD1" ] && { is_ipv4 "$P_WD1" || json_error "Invalid WAN DNS 1"; }
    [ -n "$P_WD2" ] && { is_ipv4 "$P_WD2" || json_error "Invalid WAN DNS 2"; }

    prev_mode=$(get_kv_file "$JFFS/router.conf" ROUTER_MODE bridge)
    cur_spi=$(get_kv_file "$JFFS/router.conf" SPI 1)
    cur_ping=$(get_kv_file "$JFFS/router.conf" WAN_PING 0)
    cur_mgmt=$(get_kv_file "$JFFS/router.conf" WAN_MGMT 0)
    cur_ssh=$(get_kv_file "$JFFS/router.conf" WAN_SSH 0)
    cur_mss=$(get_kv_file "$JFFS/router.conf" TCPMSS 1)
    cur_dmz=$(get_kv_file "$JFFS/router.conf" DMZ_IP "")

    need_reboot=0
    lock_cfg
    write_router_conf "$P_MODE" "$P_WPROTO" "$P_WIP" "$P_WMASK" "$P_WGW" "${P_WD1:-1.1.1.1}" "${P_WD2:-8.8.8.8}" "$P_WMTU" "$cur_spi" "$cur_ping" "$cur_mgmt" "$cur_ssh" "$cur_mss" "$cur_dmz" || { unlock_cfg; json_error "Failed saving router configuration"; }
    if [ "$P_MODE" != "bridge" ]; then
        cur_nt=$(get_conf wlan0.conf network_type 2)
        cur_lan_ip=$(get_conf sys.conf ip_lan 192.168.1.1)
        [ "$P_MODE" = "wisp" ] && target_nt="0" || target_nt="2"
        ensure_jffs_conf sys.conf
        ensure_jffs_conf wlan0.conf
        set_conf_kv "$JFFS/sys.conf" BridgeMode 4
        set_conf_kv "$JFFS/sys.conf" ip_config_method 1
        set_conf_kv "$JFFS/sys.conf" DHCPDEnabled 1
        set_conf_kv "$JFFS/sys.conf" default_gw "$cur_lan_ip"
        set_conf_kv "$JFFS/wlan0.conf" network_type "$target_nt"
        set_conf_kv "$JFFS/wlan0.conf" BridgeMode 4
        set_conf_kv "$JFFS/wlan0.conf" ip_config_method 1
        set_conf_kv "$JFFS/wlan0.conf" DHCPDEnabled 1
        set_conf_kv "$JFFS/wlan0.conf" default_gw "$cur_lan_ip"
        sync_sys_and_wlan
        [ "$target_nt" != "$cur_nt" ] && need_reboot=1
    elif [ "$prev_mode" != "bridge" ]; then
        cur_lan_ip=$(get_conf sys.conf ip_lan 192.168.1.1)
        cur_gw=$(get_conf sys.conf default_gw "")
        ensure_jffs_conf sys.conf
        ensure_jffs_conf wlan0.conf
        set_conf_kv "$JFFS/sys.conf" DHCPDEnabled 0
        set_conf_kv "$JFFS/wlan0.conf" DHCPDEnabled 0
        if [ "$cur_gw" = "$cur_lan_ip" ]; then
            set_conf_kv "$JFFS/sys.conf" default_gw "0.0.0.0"
            set_conf_kv "$JFFS/wlan0.conf" default_gw "0.0.0.0"
        fi
        sync_sys_and_wlan
    fi
    unlock_cfg
    if [ "$need_reboot" = "1" ]; then
        [ -x /bin/config_save.sh ] && /bin/config_save.sh >/dev/null 2>&1 || true
        ( sleep 2; sync; /sbin/reboot ) </dev/null >/dev/null 2>&1 &
    else
        /bin/router_apply.sh router >/dev/null 2>&1 || true
        trigger_save
    fi
    json_header
    printf '{"status":"success","reboot":%s}\n' "$need_reboot"
}

handle_wan_action() {
    case "$P_CMD" in
        renew|release) ;;
        *) json_error "Invalid WAN DHCP command" ;;
    esac
    if [ -f /tmp/wan_udhcpc.pid ]; then
        wpid=$(cat /tmp/wan_udhcpc.pid 2>/dev/null)
        case "$wpid" in
            ''|*[!0-9]*) ;;
            *)
                case "$P_CMD" in
                    renew) kill -USR1 "$wpid" 2>/dev/null || true ;;
                    release) kill -USR2 "$wpid" 2>/dev/null || true ;;
                esac
                ;;
        esac
    fi
    json_header
    echo '{"status":"success"}'
}

handle_firewall() {
    [ "$P_SPI" = "0" ] || P_SPI="1"
    [ "$P_WPING" = "1" ] || P_WPING="0"
    [ "$P_WMGMT" = "1" ] || P_WMGMT="0"
    [ "$P_WSSH" = "1" ] || P_WSSH="0"
    [ "$P_TCPMSS" = "0" ] || P_TCPMSS="1"
    [ -n "$P_DMZ" ] && { is_ipv4 "$P_DMZ" || json_error "Invalid DMZ IPv4 address"; }

    tmp_fw="/tmp/portfwd.stage.$$"
    : > "$tmp_fw"
    fw_cnt=0
    old_ifs="$IFS"
    IFS='
'
    for line in $P_PORTFWD; do
        line=$(wap_trim_ws "$line")
        [ -z "$line" ] && continue
        IFS='|' read -r f_name f_proto f_s f_e f_ip f_int f_en <<EOF
$line
EOF
        is_host "${f_name:-rule}" || { rm -f "$tmp_fw"; IFS="$old_ifs"; json_error "Invalid port forward name"; }
        case "$f_proto" in tcp|udp|both) ;; *) rm -f "$tmp_fw"; IFS="$old_ifs"; json_error "Invalid protocol: $f_proto" ;; esac
        is_uint_range "$f_s" 1 65535 && is_uint_range "$f_e" "$f_s" 65535 || { rm -f "$tmp_fw"; IFS="$old_ifs"; json_error "Invalid external port range"; }
        is_ipv4 "$f_ip" || { rm -f "$tmp_fw"; IFS="$old_ifs"; json_error "Invalid target LAN IPv4: $f_ip"; }
        [ -z "$f_int" ] && f_int="0"
        is_uint_range "$f_int" 0 65535 || { rm -f "$tmp_fw"; IFS="$old_ifs"; json_error "Invalid internal port"; }
        [ "$f_en" = "0" ] || f_en="1"
        fw_cnt=$((fw_cnt + 1))
        [ "$fw_cnt" -gt 32 ] && { rm -f "$tmp_fw"; IFS="$old_ifs"; json_error "Maximum 32 port forwarding rules supported"; }
        printf '%s|%s|%s|%s|%s|%s|%s\n' "${f_name:-rule}" "$f_proto" "$f_s" "$f_e" "$f_ip" "$f_int" "$f_en" >> "$tmp_fw"
    done
    IFS="$old_ifs"

    cur_rm=$(get_kv_file "$JFFS/router.conf" ROUTER_MODE bridge)
    cur_wp=$(get_kv_file "$JFFS/router.conf" WAN_PROTO dhcp)
    cur_wip=$(get_kv_file "$JFFS/router.conf" WAN_IP "")
    cur_wmk=$(get_kv_file "$JFFS/router.conf" WAN_MASK 255.255.255.0)
    cur_wgw=$(get_kv_file "$JFFS/router.conf" WAN_GW "")
    cur_wd1=$(get_kv_file "$JFFS/router.conf" WAN_DNS1 1.1.1.1)
    cur_wd2=$(get_kv_file "$JFFS/router.conf" WAN_DNS2 8.8.8.8)
    cur_mtu=$(get_kv_file "$JFFS/router.conf" WAN_MTU 1500)
    lock_cfg
    write_router_conf "$cur_rm" "$cur_wp" "$cur_wip" "$cur_wmk" "$cur_wgw" "$cur_wd1" "$cur_wd2" "$cur_mtu" "$P_SPI" "$P_WPING" "$P_WMGMT" "$P_WSSH" "$P_TCPMSS" "$P_DMZ" || { rm -f "$tmp_fw"; unlock_cfg; json_error "Failed saving firewall configuration"; }
    chmod 600 "$tmp_fw" 2>/dev/null || true
    if ! mv -f "$tmp_fw" "$JFFS/portfwd.conf" 2>/dev/null; then
        rm -f "$tmp_fw"
        unlock_cfg
        json_error "Failed saving port forwarding rules"
    fi
    unlock_cfg
    /bin/router_apply.sh firewall >/dev/null 2>&1 || true
    trigger_save
    json_header
    echo '{"status":"success"}'
}

handle_dhcp_action() {
    case "$P_CMD" in
        renew) killall -USR1 udhcpc 2>/dev/null || true ;;
        release) killall -USR2 udhcpc 2>/dev/null || true ;;
        *) json_error "Invalid DHCP client command" ;;
    esac
    json_header
    echo '{"status":"success"}'
}

handle_dhcp_server() {
    [ "$P_ENABLED" = "1" ] || P_ENABLED="0"
    is_ipv4 "$P_START" || json_error "Invalid DHCP Start IPv4"
    is_ipv4 "$P_END" || json_error "Invalid DHCP End IPv4"
    is_netmask "$P_SUBNET" || json_error "Invalid DHCP Subnet Mask"
    is_uint_range "$P_LEASE" 60 2592000 || json_error "Lease time must be 60..2592000s"
    [ -z "$P_DOMAIN" ] && P_DOMAIN="Local"
    is_host "$P_DOMAIN" || json_error "Invalid DHCP domain name"
    [ -n "$P_DNS1" ] && { is_ipv4 "$P_DNS1" || json_error "Invalid Primary DNS"; }
    [ -n "$P_DNS2" ] && { is_ipv4 "$P_DNS2" || json_error "Invalid Secondary DNS"; }

    # Validate & stage static leases (MAC|IP|HOST per line, max 32)
    tmp_sl="/tmp/dhcp_static.stage.$$"
    : > "$tmp_sl"
    sl_count=0
    old_ifs="$IFS"
    IFS='
'
    for line in $P_STATIC_LEASES; do
        line=$(wap_trim_ws "$line")
        [ -z "$line" ] && continue
        IFS='|' read -r s_mac s_ip s_host <<EOF
$line
EOF
        is_mac "$s_mac" || { rm -f "$tmp_sl"; IFS="$old_ifs"; json_error "Invalid MAC in static lease: $s_mac"; }
        is_ipv4 "$s_ip" || { rm -f "$tmp_sl"; IFS="$old_ifs"; json_error "Invalid IPv4 in static lease: $s_ip"; }
        [ -n "$s_host" ] && ! is_host "$s_host" && { rm -f "$tmp_sl"; IFS="$old_ifs"; json_error "Invalid hostname in static lease"; }
        sl_count=$((sl_count + 1))
        [ "$sl_count" -gt 32 ] && { rm -f "$tmp_sl"; IFS="$old_ifs"; json_error "Maximum 32 static leases supported"; }
        printf '%s|%s|%s\n' "$(printf '%s' "$s_mac" | tr '[:upper:]' '[:lower:]')" "$s_ip" "$s_host" >> "$tmp_sl"
    done
    IFS="$old_ifs"

    lock_cfg
    ensure_jffs_conf sys.conf
    ensure_jffs_conf wlan0.conf
    set_conf_kv "$JFFS/sys.conf" DHCPDEnabled "$P_ENABLED" || { rm -f "$tmp_sl"; unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/wlan0.conf" DHCPDEnabled "$P_ENABLED" || { rm -f "$tmp_sl"; unlock_cfg; json_error "Failed saving wlan0.conf"; }
    set_conf_kv "$JFFS/sys.conf" DHCPDStartAddress "$P_START" || { rm -f "$tmp_sl"; unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/sys.conf" DHCPDEndAddress "$P_END" || { rm -f "$tmp_sl"; unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/sys.conf" DHCPDSubnet "$P_SUBNET" || { rm -f "$tmp_sl"; unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/sys.conf" DHCPDLeaseTime "$P_LEASE" || { rm -f "$tmp_sl"; unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/sys.conf" DHCPDDomain "$P_DOMAIN" || { rm -f "$tmp_sl"; unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/sys.conf" DHCPDDNS1 "${P_DNS1:-1.1.1.1}" || { rm -f "$tmp_sl"; unlock_cfg; json_error "Failed saving sys.conf"; }
    set_conf_kv "$JFFS/sys.conf" DHCPDDNS2 "${P_DNS2:-8.8.8.8}" || { rm -f "$tmp_sl"; unlock_cfg; json_error "Failed saving sys.conf"; }
    chmod 600 "$tmp_sl" 2>/dev/null || true
    if ! mv -f "$tmp_sl" "$JFFS/dhcp_static.conf" 2>/dev/null; then
        rm -f "$tmp_sl"
        unlock_cfg
        json_error "Failed saving static DHCP leases"
    fi
    sync_sys_and_wlan
    unlock_cfg

    /bin/router_apply.sh dhcp >/dev/null 2>&1 || true
    trigger_save
    json_header
    echo '{"status":"success"}'
}

handle_routes() {
    tmp_rt="/tmp/routes.stage.$$"
    : > "$tmp_rt"
    rt_cnt=0
    old_ifs="$IFS"
    IFS='
'
    for line in $P_ROUTES; do
        line=$(wap_trim_ws "$line")
        [ -z "$line" ] && continue
        IFS='|' read -r r_dest r_mask r_gw r_if r_met <<EOF
$line
EOF
        is_ipv4 "$r_dest" || { rm -f "$tmp_rt"; IFS="$old_ifs"; json_error "Invalid destination IPv4: $r_dest"; }
        is_netmask "$r_mask" || { rm -f "$tmp_rt"; IFS="$old_ifs"; json_error "Invalid netmask: $r_mask"; }
        [ -n "$r_gw" ] && [ "$r_gw" != "0.0.0.0" ] && { is_ipv4 "$r_gw" || { rm -f "$tmp_rt"; IFS="$old_ifs"; json_error "Invalid gateway IPv4: $r_gw"; }; }
        [ -n "$r_if" ] && { is_valid_iface "$r_if" || { rm -f "$tmp_rt"; IFS="$old_ifs"; json_error "Invalid interface: $r_if"; }; }
        [ -n "$r_met" ] && ! is_uint_range "$r_met" 0 9999 && { rm -f "$tmp_rt"; IFS="$old_ifs"; json_error "Invalid metric: $r_met"; }
        rt_cnt=$((rt_cnt + 1))
        [ "$rt_cnt" -gt 16 ] && { rm -f "$tmp_rt"; IFS="$old_ifs"; json_error "Maximum 16 static routes supported"; }
        printf '%s|%s|%s|%s|%s\n' "$r_dest" "$r_mask" "${r_gw:-0.0.0.0}" "${r_if:-br0}" "${r_met:-0}" >> "$tmp_rt"
    done
    IFS="$old_ifs"
    lock_cfg
    mkdir -p "$JFFS" 2>/dev/null || true
    chmod 600 "$tmp_rt" 2>/dev/null || true
    if ! mv -f "$tmp_rt" "$JFFS/routes.conf" 2>/dev/null; then
        rm -f "$tmp_rt"
        unlock_cfg
        json_error "Failed saving static routes"
    fi
    unlock_cfg
    /bin/router_apply.sh routes >/dev/null 2>&1 || true
    trigger_save
    json_header
    echo '{"status":"success"}'
}

handle_vlan() {
    tmp_vl="/tmp/vlan.stage.$$"
    : > "$tmp_vl"
    vl_cnt=0
    old_ifs="$IFS"
    IFS='
'
    for line in $P_VLANS; do
        line=$(wap_trim_ws "$line")
        [ -z "$line" ] && continue
        IFS='|' read -r v_id v_if v_mode v_ip v_mask <<EOF
$line
EOF
        is_uint_range "$v_id" 2 4094 || { rm -f "$tmp_vl"; IFS="$old_ifs"; json_error "VLAN ID must be 2..4094"; }
        [ "$v_if" = "eth0" ] || { rm -f "$tmp_vl"; IFS="$old_ifs"; json_error "Only eth0 VLAN trunking is supported"; }
        [ "$v_mode" = "routed" ] || v_mode="bridge"
        if [ "$v_mode" = "routed" ]; then
            is_ipv4 "$v_ip" && is_netmask "$v_mask" || { rm -f "$tmp_vl"; IFS="$old_ifs"; json_error "Routed VLAN requires valid IPv4 and netmask"; }
        else
            v_ip=""; v_mask=""
        fi
        vl_cnt=$((vl_cnt + 1))
        [ "$vl_cnt" -gt 8 ] && { rm -f "$tmp_vl"; IFS="$old_ifs"; json_error "Maximum 8 VLANs supported"; }
        printf '%s|%s|%s|%s|%s\n' "$v_id" "$v_if" "$v_mode" "$v_ip" "$v_mask" >> "$tmp_vl"
    done
    IFS="$old_ifs"
    lock_cfg
    mkdir -p "$JFFS" 2>/dev/null || true
    chmod 600 "$tmp_vl" 2>/dev/null || true
    if ! mv -f "$tmp_vl" "$JFFS/vlan.conf" 2>/dev/null; then
        rm -f "$tmp_vl"
        unlock_cfg
        json_error "Failed saving VLAN configuration"
    fi
    unlock_cfg
    /bin/router_apply.sh vlan >/dev/null 2>&1 || true
    trigger_save
    json_header
    echo '{"status":"success"}'
}
