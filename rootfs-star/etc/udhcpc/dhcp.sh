#!/bin/sh
# Pure POSIX /bin/sh DHCP Client event handler and entry point for Cisco WAP610N
# Replaces legacy Tcl dhcp.tcl (BusyBox 1.8.1 ash, zero tclsh overhead).
#
# Options:
#   startup : start the udhcpc DHCP client with /etc/udhcpc/dhcp.sh as event handler
#   debug   : when used with startup, initializes /tmp/dhcp.log
#   kill    : kill the udhcpc DHCP client
#   bound|renew|ok : DHCP event for successful IP lease
#   fail|nak|leasefail|deconfig : DHCP event for unsuccessful IP lease
#   noreboot : suppress reboot when converting from Auto-AP to AP

set -f
[ -r /lib/wap610n_conf.sh ] && . /lib/wap610n_conf.sh

SET_HOSTNAME=0
RESOLV_CONF="/etc/resolv.conf"
LOGGING=0
REBOOT=1

startupWaitTimer=10
renewWaitTimer=15
longerWaitTimer=10

WEB_WPA_APP_DIR="/root/mtlk/etc"
WEB_COMBINED_DIR="/root/mtlk"

_CFG_LOCKED=0
_cleanup_lock() {
    if [ "$_CFG_LOCKED" = "1" ]; then
        config_unlock.sh "$$" >/dev/null 2>&1 || true
        _CFG_LOCKED=0
    fi
}
trap '_cleanup_lock' 0

update_web_ip() {
    printf 'current_lan_ip = %s\n' "$1" > /tmp/updates.ini 2>/dev/null || true
    killall -HUP webs >/dev/null 2>&1 || true
}

exit_function() {
    # Signal wps.c that udhcpc retry is permitted
    printf '1\n' > /var/retry_dhcp_client 2>/dev/null || true
    exit 0
}

# Send a debug message only when explicitly enabled via flag files
message_all() {
    _msg="$1"
    if [ -e /tmp/dhcp-dbg-telnet ] && [ -d /dev/pts ]; then
        for _pts in $(ls -1 /dev/pts 2>/dev/null); do
            [ -n "$_pts" ] && [ -c "/dev/pts/$_pts" ] && printf '%s\n' "$_msg" > "/dev/pts/$_pts" 2>/dev/null || true
        done
    fi
    if [ -e /tmp/dhcp-dbg-console ]; then
        printf '%s\n' "$_msg" > /dev/console 2>/dev/null || true
    fi
}

init_log() {
    if [ "$LOGGING" = "1" ]; then
        printf 'start\n' > /tmp/dhcp.log 2>/dev/null || true
    else
        rm -f /tmp/dhcp.log 2>/dev/null || true
    fi
}

# Write msg to /tmp/dhcp.log (capped at 32 KB) when /tmp/dhcp-dbg-file exists
log() {
    _lmsg="$1"
    if [ -e /tmp/dhcp-dbg-file ]; then
        _lsz=0
        if [ -f /tmp/dhcp.log ]; then
            _lsz=$(wc -c < /tmp/dhcp.log 2>/dev/null)
            case "$_lsz" in ''|*[!0-9]*) _lsz=0 ;; esac
        fi
        if [ "$_lsz" -gt 32768 ] 2>/dev/null; then
            printf '%s\n' "$_lmsg" > /tmp/dhcp.log 2>/dev/null || true
        else
            printf '%s\n' "$_lmsg" >> /tmp/dhcp.log 2>/dev/null || true
        fi
    fi
    message_all "DHCP: $_lmsg"
}

# Look up configuration parameter from sys.conf first, then wlan0.conf
get_parameter() {
    _key="$1"
    _val=""
    if _val=$(wap_conf_get_newest sys.conf "$_key" "") && [ -n "$_val" ]; then
        printf '%s' "$_val"
        return 0
    fi
    if _val=$(wap_conf_get_newest wlan0.conf "$_key" "") && [ -n "$_val" ]; then
        printf '%s' "$_val"
        return 0
    fi
    return 1
}

get_auto_ap() {
    _val=$(get_parameter auto_network_type)
    [ -n "$_val" ] || _val="0"
    printf '%s' "$_val"
}

get_ip_config() {
    _val=$(get_parameter ip_config_method)
    [ -n "$_val" ] || _val="0"
    printf '%s' "$_val"
}

stop_upnpd() {
    log "Stopping UPNPD"
    killall -SIGINT upnpd >/dev/null 2>&1 || true
    if pidof upnpd >/dev/null 2>&1; then
        sleep 1
        killall -9 upnpd >/dev/null 2>&1 || true
    fi
}

start_upnpd() {
    _upnp_en=$(get_parameter UPnP_Enabled)
    if [ "$_upnp_en" != "1" ]; then
        log "UPNPD disabled (UPnP_Enabled != 1)"
        return 0
    fi
    if pidof upnpd >/dev/null 2>&1; then
        return 0
    fi
    log "Starting UPNPD"
    upnpd br0 </dev/null >/dev/null 2>&1 &
}

restart_upnpd() {
    stop_upnpd
    start_upnpd
}

is_valid_ipv4() {
    case "$1" in
        ''|*[!0-9.]*|.*|*.|*..*) return 1 ;;
    esac
    _old_ifs="$IFS"
    IFS='.'
    set -- $1
    IFS="$_old_ifs"
    [ $# -eq 4 ] || return 1
    for _o in "$1" "$2" "$3" "$4"; do
        case "$_o" in ''|*[!0-9]*) return 1 ;; esac
        [ "${#_o}" -le 3 ] || return 1
        while [ "${#_o}" -gt 1 ] && [ "${_o#0}" != "$_o" ]; do
            _o="${_o#0}"
        done
        [ "$_o" -ge 0 ] && [ "$_o" -le 255 ] || return 1
    done
    return 0
}

is_safe_domain() {
    case "$1" in
        ''|*[!A-Za-z0-9._-]*) return 1 ;;
    esac
    [ "${#1}" -le 64 ]
}

is_safe_iface() {
    case "$1" in
        ''|*[!A-Za-z0-9._-]*) return 1 ;;
    esac
    return 0
}

get_wls_status() {
    if [ "$(get_parameter network_type)" = "2" ]; then
        return 0
    fi
    _st="0"
    if [ -r /tmp/wls_link_stat ]; then
        _v=$(wap_conf_get_file /tmp/wls_link_stat WLSLinksStatus "0")
        [ -n "$_v" ] && _st="$_v"
    fi
    if [ "$_st" != "0" ]; then
        log "WLS Link is UP"
        printf '1'
        return 0
    fi
    log "WLS Link is DOWN"
    printf '0'
    return 0
}

call_generic_event_script() {
    _ext="$WEB_WPA_APP_DIR/dhcp_event.sh"
    if [ -x "$_ext" ]; then
        log "call_generic_event_script:Calling $_ext"
        "$_ext" >/dev/null 2>&1 || true
    fi
}

config_nic() {
    _iface="$1"
    _ip_addr="$2"
    _mask="$3"
    _host="$4"
    _dom="$5"
    _brdcast="$6"
    _routing="$7"
    _dns="$8"

    if ! is_safe_iface "$_iface" || ! is_valid_ipv4 "$_ip_addr"; then
        log "config_nic: rejected invalid interface '$_iface' or ip '$_ip_addr'"
        return 0
    fi
    if [ -n "$_mask" ] && ! is_valid_ipv4 "$_mask"; then
        _mask=""
    fi
    if [ -n "$_brdcast" ] && ! is_valid_ipv4 "$_brdcast"; then
        _brdcast=""
    fi

    log "config_nic ip:$_ip_addr mask:$_mask host:$_host domain:$_dom brdcast:$_brdcast routing:$_routing dns:$_dns"

    if [ -n "$_brdcast" ] && [ -n "$_mask" ]; then
        ifconfig "$_iface" "$_ip_addr" broadcast "$_brdcast" netmask "$_mask" >/dev/null 2>&1 || true
    elif [ -n "$_brdcast" ]; then
        ifconfig "$_iface" "$_ip_addr" broadcast "$_brdcast" >/dev/null 2>&1 || true
    elif [ -n "$_mask" ]; then
        ifconfig "$_iface" "$_ip_addr" netmask "$_mask" >/dev/null 2>&1 || true
    else
        ifconfig "$_iface" "$_ip_addr" >/dev/null 2>&1 || true
    fi

    # Set default routes
    if [ -n "$_routing" ]; then
        log "setting routing info"
        _del_n=0
        while [ "$_del_n" -lt 16 ] && route del default dev "$_iface" >/dev/null 2>&1; do
            _del_n=$((_del_n + 1))
        done

        for _gw in $_routing; do
            if [ -n "$_gw" ] && is_valid_ipv4 "$_gw" && [ "$_gw" != "0.0.0.0" ]; then
                log ">> route add default gw $_gw dev $_iface"
                route add default gw "$_gw" dev "$_iface" >/dev/null 2>&1 || true
            fi
        done
    fi

    # Update resolver configuration
    _R=""
    if is_safe_domain "$_dom"; then
        log "setting domain $_dom"
        _R="domain ${_dom}
"
    fi
    for _ns in $_dns; do
        if [ -n "$_ns" ] && is_valid_ipv4 "$_ns" && [ "$_ns" != "0.0.0.0" ]; then
            log "Adding dns $_ns"
            _R="${_R}nameserver ${_ns}
"
        fi
    done

    log "$RESOLV_CONF contents : $_R"

    if [ -e /sbin/resolvconf ]; then
        log "using /sbin/resolvconf"
        [ -n "$_R" ] && printf '%s' "$_R" | resolvconf -a "${_iface}.udhcpc" >/dev/null 2>&1 || true
    elif [ -n "$_R" ]; then
        log "writing $RESOLV_CONF"
        printf '%s' "$_R" > "${RESOLV_CONF}.tmp.$$" 2>/dev/null && \
        chmod 644 "${RESOLV_CONF}.tmp.$$" 2>/dev/null && \
        mv -f "${RESOLV_CONF}.tmp.$$" "$RESOLV_CONF" 2>/dev/null || rm -f "${RESOLV_CONF}.tmp.$$"
    else
        log "no valid DNS servers provided; keeping existing $RESOLV_CONF"
    fi

    update_web_ip "$_ip_addr"
    call_generic_event_script
    restart_upnpd
}

wait_for_init_done() {
    _i=0
    while [ ! -e /tmp/init_done ] && [ "$_i" -lt 300 ]; do
        sleep 1
        _i=$((_i + 1))
    done
}

auto_ap_turn_off() {
    wait_for_init_done

    if ! config_lock.sh "$$" >/dev/null 2>&1; then
        log "auto_ap_turn_off: could not acquire config lock, aborting"
        return 0
    fi
    _CFG_LOCKED=1
    _tmpf="/tmp/t_sys.conf.$$"
    _ok=0
    if [ -s /mnt/jffs2/sys.conf ]; then
        grep -v 'auto_network_type' /mnt/jffs2/sys.conf > "$_tmpf" 2>/dev/null || true
        if [ -s "$_tmpf" ]; then
            if printf 'auto_network_type = 0\n' >> "$_tmpf" 2>/dev/null; then
                chmod 600 "$_tmpf" 2>/dev/null || true
                if mv -f "$_tmpf" /mnt/jffs2/sys.conf 2>/dev/null; then
                    _ok=1
                    _tmpt="/tmp/sys.conf.tmp.$$"
                    if cp -pf /mnt/jffs2/sys.conf "$_tmpt" 2>/dev/null; then
                        chmod 600 "$_tmpt" 2>/dev/null || true
                        mv -f "$_tmpt" /tmp/sys.conf 2>/dev/null || true
                    fi
                    rm -f "$_tmpt" 2>/dev/null || true
                fi
            fi
        fi
    fi
    rm -f "$_tmpf" 2>/dev/null || true
    config_unlock.sh "$$" >/dev/null 2>&1 || true
    _CFG_LOCKED=0

    if [ "$_ok" = "1" ]; then
        log "Turn OFF - AUTO AP MODE"
        config_umount.sh >/dev/null 2>&1 || true
        config_mount.sh >/dev/null 2>&1 || true
    fi
}

get_current_ip() {
    ifconfig br0 2>/dev/null | sed -n 's/.*inet addr:\([0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\).*/\1/p' | head -n 1
}

advance_retry_count() {
    _rc=0
    if [ -r /tmp/dhcp_client_retry_count ]; then
        IFS= read -r _raw < /tmp/dhcp_client_retry_count 2>/dev/null || _raw=""
        _wap_trim_into "$_raw"
        case "$_WAP_T" in
            ''|*[!0-9]*) _rc=0 ;;
            *) _rc="$_WAP_T" ;;
        esac
    fi
    _rc=$((_rc + 1))
    printf '%s\n' "$_rc" > /tmp/dhcp_client_retry_count 2>/dev/null || true
}

# Parse command line arguments
action=""
for _arg in "$@"; do
    case "$_arg" in
        startup)
            action="startup"
            ;;
        kill)
            action="kill"
            ;;
        bound|renew|ok)
            log "udhcpc event : $_arg"
            printf 'bind\n' > /tmp/dhcp_client_lease_status 2>/dev/null || true
            action="ok"
            ;;
        leasefail|deconfig|nak|fail)
            log "udhcpc event : $_arg"
            printf 'unbind\n' > /tmp/dhcp_client_lease_status 2>/dev/null || true
            if [ "$_arg" = "leasefail" ]; then
                advance_retry_count
            fi
            action="fail"
            ;;
        debug)
            LOGGING=1
            ;;
        noreboot)
            REBOOT=0
            ;;
    esac
done

# Kill udhcpc (DHCP client)
if [ "$action" = "kill" ]; then
    printf '0\n' > /tmp/dhcp_client_retry_count 2>/dev/null || true
    if [ -f /tmp/br0_udhcpc.pid ]; then
        _bp=$(cat /tmp/br0_udhcpc.pid 2>/dev/null)
        case "$_bp" in ''|*[!0-9]*) ;; *) kill "$_bp" >/dev/null 2>&1 || true ;; esac
        rm -f /tmp/br0_udhcpc.pid
    fi
    exit_function
fi

# Start udhcpc (DHCP client)
if [ "$action" = "startup" ]; then
    init_log
    log "action==startup"

    current_ip=$(wap_sysconf_get ip_lan "" jffs_first)
    [ -n "$current_ip" ] || current_ip=$(get_parameter ip_lan)
    current_netmask=$(wap_sysconf_get subnet_lan "" jffs_first)
    [ -n "$current_netmask" ] || current_netmask=$(get_parameter subnet_lan)

    log "Default IP rollback target: IP=$current_ip netmask=$current_netmask"
    printf '%s,%s\n' "$current_ip" "$current_netmask" > /var/Get_IPInfo_From_DHCP 2>/dev/null || true

    if [ ! -r /var/webCommit ]; then
        if [ -n "$current_ip" ]; then
            update_web_ip "$current_ip"
        fi
        call_generic_event_script
    fi
    rm -f /var/Get_IPInfo_From_DHCP 2>/dev/null || true

    ip_config=$(get_ip_config)
    if [ "$ip_config" = "1" ]; then
        log "Static IP configuration active (ip_config_method=1)"
        if [ "$(get_parameter auto_network_type)" = "1" ]; then
            log "Disabling auto_network_type"
            auto_ap_turn_off
        fi
    else
        if [ -f /tmp/br0_udhcpc.pid ]; then
            _bp=$(cat /tmp/br0_udhcpc.pid 2>/dev/null)
            case "$_bp" in ''|*[!0-9]*) ;; *) kill "$_bp" >/dev/null 2>&1 || true ;; esac
            rm -f /tmp/br0_udhcpc.pid
        fi
        log "Starting udhcpc daemon on br0"
        hostName=""
        if [ -r /etc/hostname ]; then
            IFS= read -r _hn < /etc/hostname 2>/dev/null || _hn=""
            _wap_trim_into "$_hn"
            hostName="$_WAP_T"
        fi
        if [ -x /etc/udhcpc/dhcp.sh ]; then
            _dhcp_script="/etc/udhcpc/dhcp.sh"
        elif [ -e /etc/udhcpc/dhcp.tcl ]; then
            _dhcp_script="/etc/udhcpc/dhcp.tcl"
        else
            _dhcp_script="$WEB_COMBINED_DIR/etc/udhcpc/dhcp.tcl"
        fi
        if [ -n "$hostName" ]; then
            udhcpc -i br0 -p /tmp/br0_udhcpc.pid -H "$hostName" -s "$_dhcp_script" -b </dev/null >/dev/null 2>&1 &
        else
            udhcpc -i br0 -p /tmp/br0_udhcpc.pid -s "$_dhcp_script" -b </dev/null >/dev/null 2>&1 &
        fi
        log "After starting udhcpc daemon"
    fi

    log "End of startup handler"
    exit_function
fi

# DHCP Bound/Renew (successfully obtained IP)
if [ "$action" = "ok" ]; then
    currentip=$(get_current_ip)
    newip="$ip"
    auto_ap=$(get_auto_ap)
    log "current IP:$currentip / new IP:$newip / auto_ap: $auto_ap "

    if [ "$auto_ap" != "1" ]; then
        if [ "$newip" != "$currentip" ]; then
            log "configuring nic to new IP:$newip"
            if [ -n "$ip" ]; then
                printf '%s,%s\n' "$ip" "$subnet" > /var/Get_IPInfo_From_DHCP 2>/dev/null || true
            fi

            if [ -r /var/webCommit ]; then
                _loopCount=0
                while [ "$_loopCount" -lt "$renewWaitTimer" ]; do
                    sleep 1
                    if [ -r /var/success_get_ip ] && [ -r /var/assign_get_ip ]; then
                        break
                    fi
                    _loopCount=$((_loopCount + 1))
                done
            fi

            config_nic "$interface" "$ip" "$subnet" "$hostname" "$domain" "$broadcast" "$router" "$dns"
            /root/mtlk/web/gui_wps_init.sh stop >/dev/null 2>&1 || true
            printf '%s\n' "$ip" > /var/currentIP 2>/dev/null || true
        else
            if [ -r /var/webCommit ]; then
                if [ -n "$ip" ]; then
                    printf '%s,%s\n' "$ip" "$subnet" > /var/Get_IPInfo_From_DHCP 2>/dev/null || true
                fi
                /root/mtlk/web/gui_wps_init.sh stop >/dev/null 2>&1 || true
                printf '%s\n' "$ip" > /var/currentIP 2>/dev/null || true
            fi
            log "IP has not changed."
        fi

        if [ -x /bin/timesync.sh ]; then
            /bin/timesync.sh --once </dev/null >/dev/null 2>&1 &
        fi
        rm -f /var/webCommit 2>/dev/null || true
        /root/mtlk/etc/umedia_kill_process.sh dhcp_timer.sh >/dev/null 2>&1 || true
        exit_function
    fi

    wlan_link_up=$(get_wls_status)
    net_type=$(get_parameter network_type)
    if [ "$wlan_link_up" = "1" ] || [ "$net_type" = "2" ]; then
        log "Disabling auto_network_mode"
        auto_ap_turn_off
        if [ "$newip" != "$currentip" ]; then
            log "configuring nic to new IP:$newip"
            config_nic "$interface" "$ip" "$subnet" "$hostname" "$domain" "$broadcast" "$router" "$dns"
        else
            log "IP has not changed."
        fi
        exit 0
    else
        log "Converting to AP"
        wait_for_init_done
        "$WEB_WPA_APP_DIR/mtlk_restore_defaults.sh" 1 0 >/dev/null 2>&1 || true
        killall -SIGINT upnpd >/dev/null 2>&1 || true
        if [ "$REBOOT" = "1" ]; then
            reboot
        fi
        exit_function
    fi
fi

# DHCP NAK / Lease FAIL / DeConfig (no IP obtained)
if [ "$action" = "fail" ]; then
    ip_config=$(get_ip_config)
    currentip=$(get_current_ip)
    static_ip=$(get_parameter ip_lan)
    log "current IP:$currentip / static IP:$static_ip / ip_config:$ip_config"

    # On failure, do not replace IP if it was already set
    if [ -n "$currentip" ] && [ "$currentip" != "0.0.0.0" ]; then
        log "DHCP failed. Keeping current IP: $currentip"
        rm -f /var/webCommit 2>/dev/null || true
        exit_function
    fi

    if [ "$ip_config" = "0" ]; then
        if [ "$currentip" != "$static_ip" ]; then
            static_mask=$(get_parameter subnet_lan)
            log "Configuring $interface to ${static_ip}:${static_mask}"
            tmp_dns="$(get_parameter primary_dns) $(get_parameter secondary_dns)"

            if [ ! -r /var/webCommit ]; then
                config_nic "$interface" "$static_ip" "$static_mask" "" "" "" "" "$tmp_dns"
            else
                originalIP=""
                if [ -r /var/currentIP ]; then
                    IFS= read -r _cip < /var/currentIP 2>/dev/null || _cip=""
                    _wap_trim_into "$_cip"
                    originalIP="$_WAP_T"
                fi
                [ -n "$originalIP" ] || originalIP="$static_ip"
                orig_mask="$subnet"
                [ -n "$orig_mask" ] || orig_mask="$static_mask"
                if [ -n "$originalIP" ]; then
                    config_nic "$interface" "$originalIP" "$orig_mask" "" "" "" "" ""
                fi
            fi
        else
            log "Nothing has changed."
        fi
    else
        # Static IP mode active - never reset bridge IP to 0.0.0.0
        log "dhcp.sh: Static IP mode, keeping interface IP intact"
    fi

    log "Done"
    rm -f /var/webCommit 2>/dev/null || true
    exit_function
fi

log "unknown action $action . Aborting"
exit 0
