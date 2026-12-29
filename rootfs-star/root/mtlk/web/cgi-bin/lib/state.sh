# Read-only GET state JSON emitter for router_ctl.cgi
# Lazy-loaded only for GET requests

lines_to_json_array() {
    f="$1"
    if [ ! -s "$f" ]; then
        printf '[]'
        return 0
    fi
    # BusyBox 1.8.1 tr misparses octal ranges as literal '-'; strip control chars in awk.
    awk '
    BEGIN { printf "["; first = 1 }
    /^[ \t]*($|#)/ { next }
    {
        gsub(/[\001-\010\013\014\016-\037\177]/, "")
        gsub(/\r/, "")
        gsub(/\\/, "\\\\")
        gsub(/"/, "\\\"")
        gsub(/\t/, "\\t")
        if (!first) printf ","
        first = 0
        printf "\"%s\"", $0
    }
    END { printf "]" }' "$f" 2>/dev/null || printf '[]'
}

active_leases_json() {
    if [ -s /tmp/udhcpd.leases ] && command -v dumpleases >/dev/null 2>&1; then
        dumpleases -f /tmp/udhcpd.leases 2>/dev/null | awk '
        BEGIN { printf "["; first = 1 }
        NR > 1 && NF >= 3 && $1 ~ /^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$/ {
            mac = $1; ip = $2
            exp_str = ""
            for (i = 3; i <= NF; i++) exp_str = exp_str (i == 3 ? "" : " ") $i
            gsub(/\\/, "\\\\", exp_str); gsub(/"/, "\\\"", exp_str)
            if (!first) printf ","
            first = 0
            printf "{\"mac\":\"%s\",\"ip\":\"%s\",\"expires\":\"%s\"}", mac, ip, exp_str
        }
        END { printf "]" }' 2>/dev/null || printf '[]'
    else
        printf '[]'
    fi
}

emit_state_json() {
    net_type=$(get_conf wlan0.conf network_type 2)
    br_mode=$(get_conf sys.conf BridgeMode 4)
    loop_br=$(get_conf sys.conf LoopBreakingEnabled 0)
    mac_clone=$(get_conf sys.conf MacCloningAddr 0)

    dhcp_en=$(get_conf sys.conf DHCPDEnabled 1)
    dhcp_st=$(get_conf sys.conf DHCPDStartAddress 192.168.1.10)
    dhcp_end=$(get_conf sys.conf DHCPDEndAddress 192.168.1.20)
    dhcp_sub=$(get_conf sys.conf DHCPDSubnet 255.255.255.0)
    dhcp_lt=$(get_conf sys.conf DHCPDLeaseTime 864000)
    dhcp_dom=$(get_conf sys.conf DHCPDDomain Local)
    dhcp_d1=$(get_conf sys.conf DHCPDDNS1 1.1.1.1)
    dhcp_d2=$(get_conf sys.conf DHCPDDNS2 8.8.8.8)
    dhcp_run=0
    pidof udhcpd >/dev/null 2>&1 && dhcp_run=1

    acl_mode=$(read_proc_wlan AclMode || get_conf wlan0.conf AclMode 0)
    if [ -r /proc/sys/dev/mtlk/wlan0/ACL ]; then
        acl_raw=$(tr '\r\n' '  ' < /proc/sys/dev/mtlk/wlan0/ACL 2>/dev/null)
        acl_raw=$(wap_trim_ws "$acl_raw")
    else
        acl_raw=$(get_conf wlan0.conf ACL "")
    fi

    rf_maxc=$(read_proc_wlan MaxConnections || get_conf wlan0.conf MaxConnections 16)
    rf_bcn=$(read_proc_wlan BeaconPeriod || get_conf wlan0.conf BeaconPeriod 100)
    rf_dtim=$(read_proc_wlan DTIMPeriod || get_conf wlan0.conf DTIMPeriod 5)
    rf_rts=$(iwconfig wlan0 2>/dev/null | sed -n 's/.*RTS thr[:=]\([0-9][0-9]*\).*/\1/p' | head -n 1)
    [ -n "$rf_rts" ] || rf_rts=$(get_conf wlan0.conf RTSThreshold 1600)
    rf_sp=$(read_proc_wlan ShortPreamble || get_conf wlan0.conf ShortPreamble 1)
    rf_ss=$(read_proc_wlan ShortSlotTimeOptionEnabled || get_conf wlan0.conf ShortSlotTimeOptionEnabled 1)
    rf_stbc=$(read_proc_wlan STBC || get_conf wlan0.conf STBC 0)
    rf_sgi=$(read_proc_wlan ShortCyclicPrefix || get_conf wlan0.conf ShortCyclicPrefix 0)
    rf_ska=$(read_proc_wlan StaKeepaliveTimeout || get_conf wlan0.conf StaKeepaliveTimeout 60000)

    qos_en="0"; qos_dn="0"; qos_up="0"
    if [ -r "$JFFS/qos.conf" ]; then
        while IFS='=' read -r _k _v || [ -n "$_k" ]; do
            _wap_trim_into "$_v"; _v="$_WAP_T"
            case "$_k" in
                ENABLED) [ -n "$_v" ] && qos_en="$_v" ;;
                DOWN_KBPS) [ -n "$_v" ] && qos_dn="$_v" ;;
                UP_KBPS) [ -n "$_v" ] && qos_up="$_v" ;;
            esac
        done < "$JFFS/qos.conf"
    fi

    dd_en="0"; dd_pv="noip"; dd_hn=""; dd_un=""; dd_pw=""; dd_tk=""; dd_cu=""; dd_iv="600"
    if [ -r "$JFFS/ddns.conf" ]; then
        while IFS='=' read -r _k _v || [ -n "$_k" ]; do
            _wap_trim_into "$_v"; _v="$_WAP_T"
            case "$_k" in
                ENABLED) [ -n "$_v" ] && dd_en="$_v" ;;
                PROVIDER) [ -n "$_v" ] && dd_pv="$_v" ;;
                HOSTNAME) dd_hn="$_v" ;;
                USERNAME) dd_un="$_v" ;;
                PASSWORD) dd_pw="$_v" ;;
                TOKEN) dd_tk="$_v" ;;
                CUSTOM_URL) dd_cu="$_v" ;;
                INTERVAL) [ -n "$_v" ] && dd_iv="$_v" ;;
            esac
        done < "$JFFS/ddns.conf"
    fi
    dd_has_pw=0; [ -n "$dd_pw" ] && dd_has_pw=1
    dd_has_tk=0; [ -n "$dd_tk" ] && dd_has_tk=1
    dd_run=0; is_pidfile_alive /tmp/ddns_updater.pid && dd_run=1
    [ "$dd_run" = "0" ] && ps ww 2>/dev/null | grep -q '[d]dns_updater\.sh' && dd_run=1
    dd_st=$(cat /tmp/ddns.status 2>/dev/null || echo "")

    wd_en="0"; wd_tg="1.1.1.1"; wd_iv="60"; wd_mf="5"; wd_ac="recover"
    if [ -r "$JFFS/watchdog.conf" ]; then
        while IFS='=' read -r _k _v || [ -n "$_k" ]; do
            _wap_trim_into "$_v"; _v="$_WAP_T"
            case "$_k" in
                ENABLED) [ -n "$_v" ] && wd_en="$_v" ;;
                TARGET) [ -n "$_v" ] && wd_tg="$_v" ;;
                INTERVAL) [ -n "$_v" ] && wd_iv="$_v" ;;
                MAX_FAIL) [ -n "$_v" ] && wd_mf="$_v" ;;
                ACTION) [ -n "$_v" ] && wd_ac="$_v" ;;
            esac
        done < "$JFFS/watchdog.conf"
    fi
    wd_run=0; is_pidfile_alive /tmp/net_watchdog.pid && wd_run=1
    [ "$wd_run" = "0" ] && ps ww 2>/dev/null | grep -q '[n]et_watchdog\.sh' && wd_run=1
    wd_log=$(cat /tmp/watchdog.log 2>/dev/null || echo "")

    tz_val=$(head -n 1 /etc/TZ 2>/dev/null | tr -d ' \t\r\n')
    [ -z "$tz_val" ] && tz_val=$(head -n 1 "$JFFS/tz.conf" 2>/dev/null | tr -d ' \t\r\n')
    now_str=$(date '+%Y-%m-%d %H:%M:%S %Z' 2>/dev/null || date 2>/dev/null || echo "")
    ts_log=$(cat /tmp/timesync.log 2>/dev/null || echo "")
    led_night=$(get_kv_file "$JFFS/led.conf" NIGHT_MODE 0)
    has_vlan=0; [ -f /lib/modules/2.6.16-star/net/8021q.ko ] && has_vlan=1
    ssh_keys=$(cat "$JFFS/dropbear/authorized_keys" 2>/dev/null || cat /root/.ssh/authorized_keys 2>/dev/null || echo "")
    rc_local=$(cat "$JFFS/rc.local" 2>/dev/null || echo "")

    j_static=$(lines_to_json_array "$JFFS/dhcp_static.conf")
    j_active=$(active_leases_json)
    j_routes=$(lines_to_json_array "$JFFS/routes.conf")
    j_vlans=$(lines_to_json_array "$JFFS/vlan.conf")
    j_fwd=$(lines_to_json_array "$JFFS/portfwd.conf")

    rt_mode="bridge"; rt_proto="dhcp"; rt_wip=""; rt_wmk="255.255.255.0"; rt_wgw=""
    rt_wd1="1.1.1.1"; rt_wd2="8.8.8.8"; rt_mtu="1500"
    fw_spi="1"; fw_ping="0"; fw_mgmt="0"; fw_ssh="0"; fw_mss="1"; fw_dmz=""
    if [ -r "$JFFS/router.conf" ]; then
        while IFS='=' read -r _k _v || [ -n "$_k" ]; do
            _wap_trim_into "$_v"; _v="$_WAP_T"
            case "$_k" in
                ROUTER_MODE) [ -n "$_v" ] && rt_mode="$_v" ;;
                WAN_PROTO) [ -n "$_v" ] && rt_proto="$_v" ;;
                WAN_IP) rt_wip="$_v" ;;
                WAN_MASK) [ -n "$_v" ] && rt_wmk="$_v" ;;
                WAN_GW) rt_wgw="$_v" ;;
                WAN_DNS1) [ -n "$_v" ] && rt_wd1="$_v" ;;
                WAN_DNS2) [ -n "$_v" ] && rt_wd2="$_v" ;;
                WAN_MTU) [ -n "$_v" ] && rt_mtu="$_v" ;;
                SPI) [ -n "$_v" ] && fw_spi="$_v" ;;
                WAN_PING) [ -n "$_v" ] && fw_ping="$_v" ;;
                WAN_MGMT) [ -n "$_v" ] && fw_mgmt="$_v" ;;
                WAN_SSH) [ -n "$_v" ] && fw_ssh="$_v" ;;
                TCPMSS) [ -n "$_v" ] && fw_mss="$_v" ;;
                DMZ_IP) fw_dmz="$_v" ;;
            esac
        done < "$JFFS/router.conf"
    fi
    [ "$rt_mode" = "wisp" ] && rt_wif="wlan0" || rt_wif="eth0"
    [ "$rt_mode" = "bridge" ] && rt_wif=""
    lw_ip=""; lw_mk=""; lw_gw=""; lw_dn=""
    if [ -r /tmp/wan_status.conf ]; then
        while IFS='=' read -r _k _v || [ -n "$_k" ]; do
            _wap_trim_into "$_v"; _v="$_WAP_T"
            case "$_k" in
                WAN_IP) lw_ip="$_v" ;;
                WAN_MASK) lw_mk="$_v" ;;
                WAN_GW) lw_gw="$_v" ;;
                WAN_DNS) lw_dn="$_v" ;;
            esac
        done < /tmp/wan_status.conf
    fi
    if [ -n "$rt_wif" ]; then
        if_ip=$(ifconfig "$rt_wif" 2>/dev/null | sed -n 's/.*inet addr:\([0-9.]*\).*/\1/p' | head -n 1)
        if_mk=$(ifconfig "$rt_wif" 2>/dev/null | sed -n 's/.*Mask:\([0-9.]*\).*/\1/p' | head -n 1)
        [ -n "$if_ip" ] && lw_ip="$if_ip"
        [ -n "$if_mk" ] && lw_mk="$if_mk"
    fi
    if_gw=$(awk '
        function h2d(s,  i,c,v,n) {
            n=0
            for(i=1;i<=length(s);i++){
                c=substr(s,i,1)
                v=index("0123456789abcdefABCDEF",c)-1
                if(v>=16) v-=6
                if(v>=0) n=n*16+v
            }
            return n
        }
        $1!="Iface" && $2=="00000000" && $3!="00000000" {
            h=$3
            printf "%d.%d.%d.%d", h2d(substr(h,7,2)), h2d(substr(h,5,2)), h2d(substr(h,3,2)), h2d(substr(h,1,2))
            exit
        }' /proc/net/route 2>/dev/null)
    [ -n "$if_gw" ] && lw_gw="$if_gw"
    if_dn=$(awk '/^nameserver[ \t]+/{ if(o) o=o", "$2; else o=$2 } END{print o}' /tmp/resolv.conf 2>/dev/null)
    [ -z "$if_dn" ] && if_dn=$(awk '/^nameserver[ \t]+/{ if(o) o=o", "$2; else o=$2 } END{print o}' /etc/resolv.conf 2>/dev/null)
    [ -n "$if_dn" ] && lw_dn="$if_dn"
    has_nat=0; [ -x /sbin/mini-nat ] && [ -r /proc/net/ip_conntrack ] && has_nat=1
    ct_cnt=0; [ -r /proc/net/ip_conntrack ] && ct_cnt=$(wc -l < /proc/net/ip_conntrack 2>/dev/null | tr -d ' ')
    [ -n "$ct_cnt" ] || ct_cnt=0

    json_header
    printf '{"status":"success",'
    printf '"opmode":{"network_type":"%s","bridge_mode":"%s","loop_breaking":"%s","mac_cloning_addr":"%s"},' \
        "$(jstr "$net_type")" "$(jstr "$br_mode")" \
        "$(jstr "$loop_br")" "$(jstr "$mac_clone")"
    printf '"dhcp":{"enabled":"%s","start":"%s","end":"%s","subnet":"%s","lease_time":"%s","domain":"%s","dns1":"%s","dns2":"%s","running":%s,"static_leases":%s,"active_leases":%s},' \
        "$(jstr "$dhcp_en")" "$(jstr "$dhcp_st")" \
        "$(jstr "$dhcp_end")" "$(jstr "$dhcp_sub")" \
        "$(jstr "$dhcp_lt")" "$(jstr "$dhcp_dom")" \
        "$(jstr "$dhcp_d1")" "$(jstr "$dhcp_d2")" \
        "$dhcp_run" "$j_static" "$j_active"
    printf '"acl":{"mode":"%s","raw":"%s"},' \
        "$(jstr "$acl_mode")" "$(jstr "$acl_raw")"
    printf '"rf":{"max_conn":"%s","beacon":"%s","dtim":"%s","rts":"%s","short_preamble":"%s","short_slot":"%s","stbc":"%s","short_gi":"%s","sta_ka_to":"%s"},' \
        "$(jstr "$rf_maxc")" "$(jstr "$rf_bcn")" \
        "$(jstr "$rf_dtim")" "$(jstr "$rf_rts")" \
        "$(jstr "$rf_sp")" "$(jstr "$rf_ss")" \
        "$(jstr "$rf_stbc")" "$(jstr "$rf_sgi")" \
        "$(jstr "$rf_ska")"
    printf '"routes":%s,"vlans":%s,' "$j_routes" "$j_vlans"
    printf '"router":{"mode":"%s","wan_proto":"%s","wan_if":"%s","wan_ip":"%s","wan_mask":"%s","wan_gw":"%s","wan_dns1":"%s","wan_dns2":"%s","wan_mtu":"%s","spi":"%s","wan_ping":"%s","wan_mgmt":"%s","wan_ssh":"%s","tcpmss":"%s","dmz_ip":"%s","live_wan_ip":"%s","live_wan_mask":"%s","live_wan_gw":"%s","live_wan_dns":"%s","has_nat":%s,"conntrack_count":%s,"portfwd":%s},' \
        "$(jstr "$rt_mode")" "$(jstr "$rt_proto")" \
        "$(jstr "$rt_wif")" "$(jstr "$rt_wip")" \
        "$(jstr "$rt_wmk")" "$(jstr "$rt_wgw")" \
        "$(jstr "$rt_wd1")" "$(jstr "$rt_wd2")" \
        "$(jstr "$rt_mtu")" "$(jstr "$fw_spi")" \
        "$(jstr "$fw_ping")" "$(jstr "$fw_mgmt")" \
        "$(jstr "$fw_ssh")" "$(jstr "$fw_mss")" \
        "$(jstr "$fw_dmz")" "$(jstr "$lw_ip")" \
        "$(jstr "$lw_mk")" "$(jstr "$lw_gw")" \
        "$(jstr "$lw_dn")" "$has_nat" "$ct_cnt" "$j_fwd"
    printf '"qos":{"enabled":"%s","down_kbps":"%s","up_kbps":"%s"},' \
        "$(jstr "$qos_en")" "$(jstr "$qos_dn")" "$(jstr "$qos_up")"
    printf '"ddns":{"enabled":"%s","provider":"%s","hostname":"%s","username":"%s","has_pass":%s,"has_token":%s,"custom_url":"%s","interval":"%s","running":%s,"status":"%s"},' \
        "$(jstr "$dd_en")" "$(jstr "$dd_pv")" \
        "$(jstr "$dd_hn")" "$(jstr "$dd_un")" \
        "$dd_has_pw" "$dd_has_tk" "$(jstr "$dd_cu")" \
        "$(jstr "$dd_iv")" "$dd_run" "$(jstr "$dd_st")"
    printf '"watchdog":{"enabled":"%s","target":"%s","interval":"%s","max_fail":"%s","action":"%s","running":%s,"log":"%s"},' \
        "$(jstr "$wd_en")" "$(jstr "$wd_tg")" \
        "$(jstr "$wd_iv")" "$(jstr "$wd_mf")" \
        "$(jstr "$wd_ac")" "$wd_run" "$(jstr "$wd_log")"
    jffs_used_kb=0; jffs_total_kb=0; jffs_pct=0
    if _df=$(df -k "$JFFS" 2>/dev/null | awk 'NR==2{print $2, $3, $5}'); then
        set -- $_df
        jffs_total_kb="${1:-0}"
        jffs_used_kb="${2:-0}"
        jffs_pct="${3%%%}"
    fi
    flash_save_err=""
    [ -s /tmp/config_save.err ] && flash_save_err=$(head -n 1 /tmp/config_save.err 2>/dev/null || echo "")
    rem_ssh=$(get_conf sys.conf SSH_Enabled 1)
    rem_telnet=$(get_conf sys.conf Telnet_Enabled 0)
    rem_wmgmt=$(get_conf sys.conf WirelessMgmtEnabled 1)
    rem_upnp=$(get_conf sys.conf UPnP_Enabled 0)
    rem_sshj=$(get_conf sys.conf SSHJ_Enabled 0)
    rem_sshj_u=$(get_conf sys.conf SSHJ_User "")
    rem_sshj_h=$(get_conf sys.conf SSHJ_Host wap610n)
    printf '"system":{"tz":"%s","now":"%s","timesync_log":"%s","led_night":"%s","has_vlan_mod":%s,"ssh_keys":"%s","rc_local":"%s","jffs_used_kb":%s,"jffs_total_kb":%s,"jffs_pct":%s,"flash_save_err":"%s"},' \
        "$(jstr "$tz_val")" "$(jstr "$now_str")" \
        "$(jstr "$ts_log")" "$(jstr "$led_night")" \
        "$has_vlan" "$(jstr "$ssh_keys")" "$(jstr "$rc_local")" \
        "${jffs_used_kb:-0}" "${jffs_total_kb:-0}" "${jffs_pct:-0}" \
        "$(jstr "$flash_save_err")"
    printf '"remote":{"ssh_enabled":"%s","telnet_enabled":"%s","wireless_mgmt":"%s","upnp_enabled":"%s","sshj_enabled":"%s","sshj_user":"%s","sshj_host":"%s"}}\n' \
        "$(jstr "$rem_ssh")" "$(jstr "$rem_telnet")" \
        "$(jstr "$rem_wmgmt")" "$(jstr "$rem_upnp")" \
        "$(jstr "$rem_sshj")" "$(jstr "$rem_sshj_u")" \
        "$(jstr "$rem_sshj_h")"
}
