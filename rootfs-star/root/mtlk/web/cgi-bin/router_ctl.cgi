#!/bin/sh
# Unified Hardened Router Control CGI for Cisco Linksys WAP610N (Phase 1)

JFFS="/mnt/jffs2"
set -f
[ -r /lib/wap610n_conf.sh ] && . /lib/wap610n_conf.sh

# Retrieve admin password from system configuration (/mnt/jffs2 first)
ADMIN_PASS=$(wap_admin_pass)

# Authenticate request fail-closed
if [ -n "$HTTP_AUTHORIZATION" ]; then
    AUTH_IN=$(printf '%s' "$HTTP_AUTHORIZATION" | sed 's/^[Bb]asic //')
    EXPECTED_AUTH=$(printf '%s' "admin:$ADMIN_PASS" | uuencode -m - 2>/dev/null | sed '1d;$d' | tr -d '\r\n')
    if [ -z "$ADMIN_PASS" ] || [ -z "$EXPECTED_AUTH" ] || [ "$AUTH_IN" != "$EXPECTED_AUTH" ]; then
        echo "Content-Type: application/json"
        echo ""
        echo '{"status":"error","message":"Unauthorized"}'
        exit 0
    fi
elif [ -z "$REMOTE_USER" ] && { [ -z "$SERVER_SOFTWARE" ] || [ -z "$GATEWAY_INTERFACE" ]; }; then
    echo "Content-Type: application/json"
    echo ""
    echo '{"status":"error","message":"Unauthorized"}'
    exit 0
fi

# CSRF / Same-Origin check on state-changing POST requests
if ! wap_cgi_check_origin; then
    echo "Status: 403 Forbidden"
    echo "Content-Type: application/json"
    echo ""
    echo '{"status":"error","message":"Forbidden: Cross-origin request rejected"}'
    exit 0
fi

json_header() {
    echo "Content-Type: application/json"
    echo "Pragma: no-cache"
    echo "Cache-Control: no-store"
    echo ""
}

json_error() {
    json_header
    printf '{"status":"error","message":"%s"}\n' "$(printf '%s' "$1" | tr -d '\"\\\r\n')"
    exit 0
}

json_esc() {
    tr -d '\001-\010\013\014\016-\037\177' | awk '{
        gsub(/\\/, "\\\\")
        gsub(/"/, "\\\"")
        gsub(/\r/, "")
        gsub(/\t/, "\\t")
        if (NR > 1) printf "\\n"
        printf "%s", $0
    }'
}

# Zero-fork JSON string escaper for common safe ASCII values; falls back to awk only when needed
jstr() {
    case "$1" in
        '') return 0 ;;
        *[!A-Za-z0-9._:/@+,\ -]*)
            printf '%s' "$1" | json_esc
            ;;
        *)
            printf '%s' "$1"
            ;;
    esac
}

url_decode() {
    case "$1" in
        *[%+]*) ;;
        *) printf '%s' "$1"; return 0 ;;
    esac
    printf '%s' "$1" | awk '
    BEGIN {
        for (i = 0; i < 256; i++) hex[sprintf("%02x", i)] = sprintf("%c", i)
        for (i = 0; i < 256; i++) hex[sprintf("%02X", i)] = sprintf("%c", i)
    }
    {
        gsub(/\+/, " ", $0)
        out = ""
        n = length($0)
        for (i = 1; i <= n; i++) {
            c = substr($0, i, 1)
            if (c == "%" && i + 2 <= n) {
                code = substr($0, i + 1, 2)
                if (code in hex) {
                    out = out hex[code]
                    i += 2
                    continue
                }
            }
            out = out c
        }
        printf "%s", out
    }'
}

is_ipv4() {
    case "$1" in
        [0-9]*.[0-9]*.[0-9]*.[0-9]*)
            IFS='.' read -r _a _b _c _d <<EOF
$1
EOF
            for _o in "$_a" "$_b" "$_c" "$_d"; do
                case "$_o" in ''|*[!0-9]*) return 1 ;; esac
                [ "$_o" -ge 0 ] && [ "$_o" -le 255 ] || return 1
            done
            [ "$_a" -ne 0 ] && [ "$_a" -ne 127 ] && [ "$_a" -lt 224 ] || return 1
            return 0
            ;;
        *) return 1 ;;
    esac
}

is_netmask() {
    case "$1" in ''|*[!0-9.]*) return 1 ;; esac
    awk -v m="$1" 'BEGIN {
        n = split(m, o, ".")
        if (n != 4) exit 1
        for (i = 1; i <= 4; i++) {
            if (o[i] == "" || o[i] < 0 || o[i] > 255) exit 1
        }
        if (o[1] != 255) exit 1
        ok = 1; z = 0
        for (i = 1; i <= 4; i++) {
            v = o[i]
            for (b = 7; b >= 0; b--) {
                bit = int(v / (2 ^ b)) % 2
                if (z && bit == 1) { ok = 0; break }
                if (bit == 0) z = 1
            }
        }
        if (!ok || (o[4] == 255)) exit 1
        exit 0
    }'
}

is_mac() {
    case "$1" in
        [0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f])
            return 0 ;;
        *) return 1 ;;
    esac
}

is_uint_range() {
    case "$1" in ''|*[!0-9]*) return 1 ;; esac
    [ "$1" -ge "$2" ] 2>/dev/null && [ "$1" -le "$3" ] 2>/dev/null
}

is_host() {
    case "$1" in
        [A-Za-z0-9]*) ;;
        *) return 1 ;;
    esac
    case "$1" in
        *[!A-Za-z0-9._-]*) return 1 ;;
    esac
    [ ${#1} -le 64 ]
}

is_valid_iface() {
    case "$1" in
        br0|eth0|wlan0) return 0 ;;
        eth0.*) is_uint_range "${1#eth0.}" 2 4094 ;;
        *) return 1 ;;
    esac
}

is_tz() {
    case "$1" in
        ''|/*|*..*|*[!A-Za-z0-9+:,./-]*) return 1 ;;
    esac
    [ ${#1} -le 32 ]
}

is_pidfile_alive() {
    pf="$1"
    [ -f "$pf" ] || return 1
    pid=$(cat "$pf" 2>/dev/null)
    case "$pid" in ''|*[!0-9]*) return 1 ;; esac
    kill -0 "$pid" 2>/dev/null
}

get_conf() {
    wap_conf_get_newest "$1" "$2" "$3"
}

get_kv_file() {
    wap_conf_get_file "$1" "$2" "$3"
}

ensure_jffs_conf() {
    name="$1"
    mkdir -p "$JFFS" 2>/dev/null || true
    if [ ! -s "$JFFS/$name" ]; then
        if [ -s "/tmp/$name" ]; then
            cp -af "/tmp/$name" "$JFFS/$name" 2>/dev/null || true
        elif [ -s "/root/mtlk/etc/$name" ]; then
            cp -af "/root/mtlk/etc/$name" "$JFFS/$name" 2>/dev/null || true
        else
            : > "$JFFS/$name" 2>/dev/null || true
        fi
    fi
}

set_conf_kv() {
    target="$1"
    key="$2"
    val="$3"
    tmp_f="${target}.tmp.$$"
    if [ -f "$target" ]; then
        if ! awk -v k="$key" '$0 !~ "^[ \t]*" k "[ \t]*=" { print }' "$target" > "$tmp_f" 2>/dev/null; then
            rm -f "$tmp_f" 2>/dev/null || true
            return 1
        fi
    else
        : > "$tmp_f"
    fi
    if ! printf '%s = %s\n' "$key" "$val" >> "$tmp_f" 2>/dev/null; then
        rm -f "$tmp_f" 2>/dev/null || true
        return 1
    fi
    chmod 600 "$tmp_f" 2>/dev/null || true
    if ! mv -f "$tmp_f" "$target" 2>/dev/null; then
        rm -f "$tmp_f" 2>/dev/null || true
        return 1
    fi
    return 0
}

atomic_write() {
    target="$1"
    mode="$2"
    tmp_f="${target}.tmp.$$"
    if ! cat > "$tmp_f" 2>/dev/null; then
        rm -f "$tmp_f" 2>/dev/null || true
        return 1
    fi
    chmod "$mode" "$tmp_f" 2>/dev/null || true
    if ! mv -f "$tmp_f" "$target" 2>/dev/null; then
        rm -f "$tmp_f" 2>/dev/null || true
        return 1
    fi
    return 0
}

sync_sys_and_wlan() {
    if [ -s "$JFFS/sys.conf" ]; then
        cp -af "$JFFS/sys.conf" /tmp/sys.conf.tmp.$$ 2>/dev/null && \
        chmod 600 /tmp/sys.conf.tmp.$$ 2>/dev/null && \
        mv -f /tmp/sys.conf.tmp.$$ /tmp/sys.conf 2>/dev/null || rm -f /tmp/sys.conf.tmp.$$
    fi
    if [ -s "$JFFS/wlan0.conf" ]; then
        cp -af "$JFFS/wlan0.conf" /tmp/wlan0.conf.tmp.$$ 2>/dev/null && \
        chmod 600 /tmp/wlan0.conf.tmp.$$ 2>/dev/null && \
        mv -f /tmp/wlan0.conf.tmp.$$ /tmp/wlan0.conf 2>/dev/null || rm -f /tmp/wlan0.conf.tmp.$$
    fi
    killall -HUP webs 2>/dev/null || true
}

trigger_save() {
    if [ -x /bin/config_save.sh ]; then
        /bin/config_save.sh </dev/null >/dev/null 2>&1 &
    fi
}

read_proc_wlan() {
    p="/proc/sys/dev/mtlk/wlan0/$1"
    [ -r "$p" ] || return 1
    val=$(tr -d '\r\n' < "$p" 2>/dev/null)
    val=$(wap_trim_ws "$val")
    [ -n "$val" ] || return 1
    printf '%s' "$val"
    return 0
}

set_proc_wlan() {
    p="/proc/sys/dev/mtlk/wlan0/$1"
    if [ -w "$p" ]; then
        printf '%s\n' "$2" > "$p" 2>/dev/null || true
    fi
}

lines_to_json_array() {
    f="$1"
    if [ ! -s "$f" ]; then
        printf '[]'
        return 0
    fi
    tr -d '\001-\010\013\014\016-\037\177' < "$f" 2>/dev/null | awk '
    BEGIN { printf "["; first = 1 }
    /^[ \t]*($|#)/ { next }
    {
        gsub(/\r/, "")
        gsub(/\\/, "\\\\")
        gsub(/"/, "\\\"")
        if (!first) printf ","
        first = 0
        printf "\"%s\"", $0
    }
    END { printf "]" }' 2>/dev/null || printf '[]'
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

    dd_en="0"; dd_pv="duckdns"; dd_hn=""; dd_un=""; dd_pw=""; dd_tk=""; dd_cu=""; dd_iv="600"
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
    [ "$dd_run" = "0" ] && ps 2>/dev/null | grep -q '[d]dns_updater\.sh' && dd_run=1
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
    [ "$wd_run" = "0" ] && ps 2>/dev/null | grep -q '[n]et_watchdog\.sh' && wd_run=1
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
    printf '"system":{"tz":"%s","now":"%s","timesync_log":"%s","led_night":"%s","has_vlan_mod":%s,"ssh_keys":"%s","rc_local":"%s"}}\n' \
        "$(jstr "$tz_val")" "$(jstr "$now_str")" \
        "$(jstr "$ts_log")" "$(jstr "$led_night")" \
        "$has_vlan" "$(jstr "$ssh_keys")" "$(jstr "$rc_local")"
}

QUERY="${QUERY_STRING}"
if [ "$REQUEST_METHOD" = "POST" ] && [ -n "$CONTENT_LENGTH" ]; then
    case "$CONTENT_LENGTH" in *[!0-9]*) CONTENT_LENGTH=0 ;; esac
    if [ "$CONTENT_LENGTH" -gt 8192 ] 2>/dev/null; then
        echo "Status: 413 Payload Too Large"
        json_header
        echo '{"status":"error","message":"Payload too large"}'
        exit 0
    fi
    if [ "$CONTENT_LENGTH" -gt 0 ] 2>/dev/null; then
        POST_DATA=$(head -c "$CONTENT_LENGTH" 2>/dev/null)
        [ -z "$QUERY" ] && QUERY="$POST_DATA" || QUERY="${QUERY}&${POST_DATA}"
    fi
fi

# Strictly read-only GET handler
if [ "$REQUEST_METHOD" = "GET" ]; then
    case "$QUERY" in
        ""|action=state*|state)
            emit_state_json
            exit 0
            ;;
        *)
            echo "Status: 405 Method Not Allowed"
            json_header
            echo '{"status":"error","message":"Method Not Allowed"}'
            exit 0
            ;;
    esac
elif [ -n "$REQUEST_METHOD" ] && [ "$REQUEST_METHOD" != "POST" ]; then
    echo "Status: 405 Method Not Allowed"
    json_header
    echo '{"status":"error","message":"Method Not Allowed"}'
    exit 0
fi

# Parse POST parameters safely
P_ACTION="" P_CMD="" P_NET_TYPE="" P_BR_MODE="" P_MAC_CLONE="" P_LOOP="" P_REBOOT=""
P_ENABLED="" P_START="" P_END="" P_SUBNET="" P_LEASE="" P_DOMAIN="" P_DNS1="" P_DNS2=""
P_STATIC_LEASES="" P_MODE="" P_MAC="" P_MACS="" P_MAX_CONN="" P_BEACON="" P_DTIM="" P_RTS=""
P_SHORT_PRE="" P_SHORT_SLOT="" P_STBC="" P_SHORT_GI="" P_STA_KA=""
P_ROUTES="" P_VLANS="" P_DOWN="" P_UP="" P_PROVIDER="" P_HOSTNAME="" P_USERNAME=""
P_PASSWORD="" P_TOKEN="" P_CUSTOM_URL="" P_INTERVAL="" P_TEST_NOW=""
P_TARGET="" P_MAX_FAIL="" P_ACT_MODE="" P_TZ="" P_NIGHT="" P_SSH_KEYS="" P_RC_LOCAL=""
P_BAND="" P_ESSID="" P_SEC="" P_PSK="" P_IPCFG="" P_IP="" P_GW=""
P_RMODE="" P_WPROTO="" P_WIP="" P_WMASK="" P_WGW="" P_WD1="" P_WD2="" P_WMTU=""
P_SPI="" P_WPING="" P_WMGMT="" P_WSSH="" P_TCPMSS="" P_DMZ="" P_PORTFWD=""

OLD_IFS="$IFS"
IFS='&'
for kv in $QUERY; do
    k="${kv%%=*}"
    v="${kv#*=}"
    [ "$k" = "$kv" ] && v=""
    case "$v" in
        *[%+]*)
            dv=$(url_decode "$v" | tr -d '\r\000')
            sl=$(printf '%s' "$dv" | tr -d '\n')
            ;;
        *)
            dv="${v%${_WAP_CR}}"
            sl="$dv"
            ;;
    esac
    case "$k" in
        action) P_ACTION="$sl" ;;
        cmd) P_CMD="$sl" ;;
        network_type) P_NET_TYPE="$sl" ;;
        bridge_mode) P_BR_MODE="$sl" ;;
        mac_cloning_addr) P_MAC_CLONE="$sl" ;;
        loop_breaking) P_LOOP="$sl" ;;
        reboot) P_REBOOT="$sl" ;;
        enabled) P_ENABLED="$sl" ;;
        start) P_START="$sl" ;;
        end) P_END="$sl" ;;
        subnet) P_SUBNET="$sl" ;;
        lease_time) P_LEASE="$sl" ;;
        domain) P_DOMAIN="$sl" ;;
        dns1) P_DNS1="$sl" ;;
        dns2) P_DNS2="$sl" ;;
        static_leases) P_STATIC_LEASES="$dv" ;;
        mode) P_MODE="$sl" ;;
        mac) P_MAC="$sl" ;;
        macs) P_MACS="$dv" ;;
        max_conn) P_MAX_CONN="$sl" ;;
        beacon) P_BEACON="$sl" ;;
        dtim) P_DTIM="$sl" ;;
        rts) P_RTS="$sl" ;;
        short_preamble) P_SHORT_PRE="$sl" ;;
        short_slot) P_SHORT_SLOT="$sl" ;;
        stbc) P_STBC="$sl" ;;
        short_gi) P_SHORT_GI="$sl" ;;
        sta_ka_to) P_STA_KA="$sl" ;;
        routes) P_ROUTES="$dv" ;;
        vlans) P_VLANS="$dv" ;;
        down_kbps) P_DOWN="$sl" ;;
        up_kbps) P_UP="$sl" ;;
        provider) P_PROVIDER="$sl" ;;
        hostname) P_HOSTNAME="$sl" ;;
        username) P_USERNAME="$sl" ;;
        password) P_PASSWORD="$sl" ;;
        token) P_TOKEN="$sl" ;;
        custom_url) P_CUSTOM_URL="$sl" ;;
        interval) P_INTERVAL="$sl" ;;
        test_now) P_TEST_NOW="$sl" ;;
        target) P_TARGET="$sl" ;;
        max_fail) P_MAX_FAIL="$sl" ;;
        action_mode) P_ACT_MODE="$sl" ;;
        tz) P_TZ="$sl" ;;
        night) P_NIGHT="$sl" ;;
        ssh_keys) P_SSH_KEYS="$dv" ;;
        rc_local) P_RC_LOCAL="$dv" ;;
        band) P_BAND="$sl" ;;
        essid) P_ESSID="$sl" ;;
        sec_mode) P_SEC="$sl" ;;
        psk) P_PSK="$sl" ;;
        ip_config_method) P_IPCFG="$sl" ;;
        ip) P_IP="$sl" ;;
        gw) P_GW="$sl" ;;
        router_mode) P_RMODE="$sl" ;;
        wan_proto) P_WPROTO="$sl" ;;
        wan_ip) P_WIP="$sl" ;;
        wan_mask) P_WMASK="$sl" ;;
        wan_gw) P_WGW="$sl" ;;
        wan_dns1) P_WD1="$sl" ;;
        wan_dns2) P_WD2="$sl" ;;
        wan_mtu) P_WMTU="$sl" ;;
        spi) P_SPI="$sl" ;;
        wan_ping) P_WPING="$sl" ;;
        wan_mgmt) P_WMGMT="$sl" ;;
        wan_ssh) P_WSSH="$sl" ;;
        tcpmss) P_TCPMSS="$sl" ;;
        dmz_ip) P_DMZ="$sl" ;;
        portfwd) P_PORTFWD="$dv" ;;
    esac
done
IFS="$OLD_IFS"

write_router_conf() {
    mkdir -p "$JFFS" 2>/dev/null || true
    {
        printf 'ROUTER_MODE=%s\n' "$1"
        printf 'WAN_PROTO=%s\n' "$2"
        printf 'WAN_IP=%s\n' "$3"
        printf 'WAN_MASK=%s\n' "$4"
        printf 'WAN_GW=%s\n' "$5"
        printf 'WAN_DNS1=%s\n' "$6"
        printf 'WAN_DNS2=%s\n' "$7"
        printf 'WAN_MTU=%s\n' "$8"
        printf 'SPI=%s\n' "$9"
        shift 9
        printf 'WAN_PING=%s\n' "$1"
        printf 'WAN_MGMT=%s\n' "$2"
        printf 'WAN_SSH=%s\n' "$3"
        printf 'TCPMSS=%s\n' "$4"
        printf 'DMZ_IP=%s\n' "$5"
    } | atomic_write "$JFFS/router.conf" 600
}

LOCKED=0
unlock_cfg() {
    if [ "$LOCKED" = "1" ] && [ -x /bin/config_unlock.sh ]; then
        /bin/config_unlock.sh $$ >/dev/null 2>&1 || true
        LOCKED=0
    fi
}
trap 'unlock_cfg' 0
trap 'exit 130' 1 2 15

lock_cfg() {
    LOCKED=0
    if [ -x /bin/config_lock.sh ]; then
        if /bin/config_lock.sh $$ >/dev/null 2>&1; then
            LOCKED=1
        else
            json_error "Configuration is busy; please retry"
        fi
    fi
}

case "$P_ACTION" in
    opmode)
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
        ;;

    quick_setup)
        [ "$P_NET_TYPE" = "0" ] || [ "$P_NET_TYPE" = "2" ] || json_error "Invalid operation mode"
        case "$P_BR_MODE" in 2|3|4) ;; *) P_BR_MODE="4" ;; esac
        [ "$P_BAND" = "0" ] || [ "$P_BAND" = "1" ] || json_error "Invalid frequency band"
        [ -n "$P_ESSID" ] && [ ${#P_ESSID} -le 32 ] || json_error "SSID must be 1-32 characters"
        case "$P_ESSID" in *\"*|*\`*|*\$*|*\\*) json_error "SSID contains unsupported shell quote characters" ;; esac
        [ "$P_SEC" = "1" ] || [ "$P_SEC" = "3" ] || [ "$P_SEC" = "keep" ] || json_error "Quick Setup supports Open (1), WPA2-AES (3), or keep"
        if [ "$P_SEC" = "3" ]; then
            [ ${#P_PSK} -ge 8 ] && [ ${#P_PSK} -le 64 ] || json_error "Passphrase must be 8-64 characters"
        fi
        [ "$P_IPCFG" = "0" ] || [ "$P_IPCFG" = "1" ] || json_error "Invalid IP config method"
        if [ "$P_IPCFG" = "1" ]; then
            is_ipv4 "$P_IP" || json_error "Invalid Bridge IPv4 address"
            is_netmask "$P_SUBNET" || json_error "Invalid Subnet Mask"
            [ -n "$P_GW" ] && { is_ipv4 "$P_GW" || json_error "Invalid Gateway IPv4"; }
        fi
        [ "$P_ENABLED" = "1" ] || P_ENABLED="0"
        [ "$P_IPCFG" = "0" ] && P_ENABLED="0"

        [ -n "$P_RMODE" ] || P_RMODE="bridge"
        case "$P_RMODE" in bridge|router|wisp) ;; *) json_error "Invalid router_mode" ;; esac
        if [ "$P_RMODE" = "bridge" ] && [ "$P_NET_TYPE" = "0" ]; then
            P_ENABLED="0"
        fi
        if [ "$P_RMODE" != "bridge" ]; then
            P_IPCFG="1"
            P_BR_MODE="4"
            [ "$P_RMODE" = "wisp" ] && P_NET_TYPE="0" || P_NET_TYPE="2"
            [ "$P_WPROTO" = "static" ] || P_WPROTO="dhcp"
            if [ "$P_WPROTO" = "static" ]; then
                is_ipv4 "$P_WIP" || json_error "Invalid WAN IPv4"
                is_netmask "$P_WMASK" || json_error "Invalid WAN Subnet Mask"
                [ -n "$P_WGW" ] && { is_ipv4 "$P_WGW" || json_error "Invalid WAN Gateway"; }
            fi
        fi

        cur_nt=$(get_conf wlan0.conf network_type 2)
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

        lock_cfg
        write_router_conf "$P_RMODE" "${P_WPROTO:-dhcp}" "$P_WIP" "${P_WMASK:-255.255.255.0}" "$P_WGW" "$cur_wd1" "$cur_wd2" "$cur_mtu" "$cur_spi" "$cur_ping" "$cur_mgmt" "$cur_ssh" "$cur_mss" "$cur_dmz" || { unlock_cfg; json_error "Failed saving router configuration"; }
        ensure_jffs_conf sys.conf
        ensure_jffs_conf wlan0.conf
        set_conf_kv "$JFFS/sys.conf" BridgeMode "$P_BR_MODE"
        set_conf_kv "$JFFS/sys.conf" ip_config_method "$P_IPCFG"
        set_conf_kv "$JFFS/sys.conf" DHCPDEnabled "$P_ENABLED"
        set_conf_kv "$JFFS/wlan0.conf" network_type "$P_NET_TYPE"
        set_conf_kv "$JFFS/wlan0.conf" BridgeMode "$P_BR_MODE"
        set_conf_kv "$JFFS/wlan0.conf" ip_config_method "$P_IPCFG"
        set_conf_kv "$JFFS/wlan0.conf" DHCPDEnabled "$P_ENABLED"
        set_conf_kv "$JFFS/wlan0.conf" FrequencyBand "$P_BAND"
        set_conf_kv "$JFFS/wlan0.conf" NetworkMode "$net_mode"
        set_conf_kv "$JFFS/wlan0.conf" NonProc_ESSID "$P_ESSID"
        set_conf_kv "$JFFS/wlan0.conf" Wildcard_ESSID "$P_ESSID"
        if [ "$P_SEC" != "keep" ]; then
            set_conf_kv "$JFFS/wlan0.conf" NonProcSecurityMode "$P_SEC"
            if [ "$P_SEC" = "3" ]; then
                set_conf_kv "$JFFS/wlan0.conf" NonProc_WPA_Personal_Mode "2"
                set_conf_kv "$JFFS/wlan0.conf" NonProc_WPA_Personal_Encapsulation "1"
                set_conf_kv "$JFFS/wlan0.conf" NonProc_WPA_Personal_PSK "$P_PSK"
            fi
        fi
        set_conf_kv "$JFFS/wlan0.conf" unconfigured "0"
        if [ "$P_IPCFG" = "1" ]; then
            set_conf_kv "$JFFS/sys.conf" ip_lan "$P_IP"
            set_conf_kv "$JFFS/sys.conf" subnet_lan "$P_SUBNET"
            set_conf_kv "$JFFS/wlan0.conf" ip_lan "$P_IP"
            set_conf_kv "$JFFS/wlan0.conf" subnet_lan "$P_SUBNET"
            if [ -n "$P_GW" ]; then
                set_conf_kv "$JFFS/sys.conf" default_gw "$P_GW"
                set_conf_kv "$JFFS/wlan0.conf" default_gw "$P_GW"
            elif [ "$P_RMODE" != "bridge" ]; then
                set_conf_kv "$JFFS/sys.conf" default_gw "$P_IP"
                set_conf_kv "$JFFS/wlan0.conf" default_gw "$P_IP"
            fi
        fi
        sync_sys_and_wlan
        unlock_cfg

        need_reboot=0
        [ "$P_NET_TYPE" != "$cur_nt" ] && need_reboot=1
        if [ "$need_reboot" = "1" ]; then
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
                        while route del default >/dev/null 2>&1; do :; done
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
        ;;

    router_mode)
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
        ;;

    wan_action)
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
        ;;

    firewall)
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
        ;;

    dhcp_action)
        case "$P_CMD" in
            renew) killall -USR1 udhcpc 2>/dev/null || true ;;
            release) killall -USR2 udhcpc 2>/dev/null || true ;;
            *) json_error "Invalid DHCP client command" ;;
        esac
        json_header
        echo '{"status":"success"}'
        ;;

    dhcp_server)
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
        set_conf_kv "$JFFS/sys.conf" DHCPDEnabled "$P_ENABLED"
        set_conf_kv "$JFFS/sys.conf" DHCPDStartAddress "$P_START"
        set_conf_kv "$JFFS/sys.conf" DHCPDEndAddress "$P_END"
        set_conf_kv "$JFFS/sys.conf" DHCPDSubnet "$P_SUBNET"
        set_conf_kv "$JFFS/sys.conf" DHCPDLeaseTime "$P_LEASE"
        set_conf_kv "$JFFS/sys.conf" DHCPDDomain "$P_DOMAIN"
        set_conf_kv "$JFFS/sys.conf" DHCPDDNS1 "${P_DNS1:-1.1.1.1}"
        set_conf_kv "$JFFS/sys.conf" DHCPDDNS2 "${P_DNS2:-8.8.8.8}"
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
        ;;

    wlan_acl)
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
        set_conf_kv "$JFFS/wlan0.conf" AclMode "$P_MODE"
        set_conf_kv "$JFFS/wlan0.conf" ACL "$acl_list"
        sync_sys_and_wlan
        unlock_cfg

        set_proc_wlan AclMode "$P_MODE"
        set_proc_wlan ACL "$acl_list"
        trigger_save
        json_header
        echo '{"status":"success"}'
        ;;

    wlan_rf)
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
        set_conf_kv "$JFFS/wlan0.conf" MaxConnections "$P_MAX_CONN"
        set_conf_kv "$JFFS/wlan0.conf" BeaconPeriod "$P_BEACON"
        set_conf_kv "$JFFS/wlan0.conf" DTIMPeriod "$P_DTIM"
        set_conf_kv "$JFFS/wlan0.conf" RTSThreshold "$P_RTS"
        set_conf_kv "$JFFS/wlan0.conf" ShortPreamble "$P_SHORT_PRE"
        set_conf_kv "$JFFS/wlan0.conf" ShortSlotTimeOptionEnabled "$P_SHORT_SLOT"
        set_conf_kv "$JFFS/wlan0.conf" STBC "$P_STBC"
        set_conf_kv "$JFFS/wlan0.conf" ShortCyclicPrefix "$P_SHORT_GI"
        set_conf_kv "$JFFS/wlan0.conf" StaKeepaliveTimeout "$P_STA_KA"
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
        ;;

    routes)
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
        ;;

    vlan)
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
        ;;

    qos)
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
        ;;

    ddns)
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
        ;;

    watchdog)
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
        ;;

    tz)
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
        ;;

    timesync)
        ok=0
        if [ -x /bin/timesync.sh ]; then
            /bin/timesync.sh --once >/dev/null 2>&1 && ok=1 || ok=0
        fi
        now_str=$(date '+%Y-%m-%d %H:%M:%S %Z' 2>/dev/null || date 2>/dev/null || echo "")
        ts_log=$(cat /tmp/timesync.log 2>/dev/null || echo "")
        json_header
        printf '{"status":"success","synced":%s,"now":"%s","timesync_log":"%s"}\n' \
            "$ok" "$(printf '%s' "$now_str" | json_esc)" "$(printf '%s' "$ts_log" | json_esc)"
        ;;

    led)
        [ "$P_NIGHT" = "1" ] || P_NIGHT="0"
        lock_cfg
        mkdir -p "$JFFS" 2>/dev/null || true
        printf 'NIGHT_MODE=%s\n' "$P_NIGHT" | atomic_write "$JFFS/led.conf" 600 || { unlock_cfg; json_error "Failed saving LED configuration"; }
        unlock_cfg
        /bin/router_apply.sh led >/dev/null 2>&1 || true
        trigger_save
        json_header
        echo '{"status":"success"}'
        ;;

    ssh_keys)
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
        ;;

    rc_local)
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
        ;;

    wol)
        is_mac "$P_MAC" || json_error "Invalid target MAC address"
        [ -x /usr/bin/ether-wake ] || json_error "ether-wake applet unavailable"
        /usr/bin/ether-wake -i br0 -b "$P_MAC" >/dev/null 2>&1 || json_error "Failed sending Wake-on-LAN packet"
        json_header
        echo '{"status":"success"}'
        ;;

    *)
        json_error "Unsupported action"
        ;;
esac
