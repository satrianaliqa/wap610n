#!/bin/sh
# BusyBox udhcpc event script strictly scoped to WAN uplink interface in NAT modes

set -f
WAN_STATUS="/tmp/wan_status.conf"
[ -n "$interface" ] || exit 1

is_ipv4() {
    case "$1" in
        ''|*[!0-9.]*) return 1 ;;
        *.*.*.*.*) return 1 ;;
        [0-9]*.[0-9]*.[0-9]*.[0-9]*)
            _old_ifs="$IFS"
            IFS='.'
            set -- $1
            IFS="$_old_ifs"
            [ "$#" -eq 4 ] || return 1
            for o in "$1" "$2" "$3" "$4"; do
                case "$o" in ''|0[0-9]*|*[!0-9]*) return 1 ;; esac
                [ "$o" -ge 0 ] && [ "$o" -le 255 ] || return 1
            done
            return 0
            ;;
        *) return 1 ;;
    esac
}

write_status() {
    tmp_st="${WAN_STATUS}.tmp.$$"
    {
        printf 'WAN_IF=%s\n' "$interface"
        printf 'WAN_IP=%s\n' "$ip"
        printf 'WAN_MASK=%s\n' "${subnet:-255.255.255.0}"
        printf 'WAN_GW=%s\n' "${router%% *}"
        printf 'WAN_DNS=%s\n' "$dns"
        printf 'WAN_LEASE=%s\n' "${lease:-0}"
    } > "$tmp_st" 2>/dev/null || return 1
    chmod 600 "$tmp_st" 2>/dev/null || true
    mv -f "$tmp_st" "$WAN_STATUS" 2>/dev/null || true
}

case "$1" in
    deconfig)
        ifconfig "$interface" 0.0.0.0 2>/dev/null || true
        _ri=0
        while [ "$_ri" -lt 16 ] && route del default dev "$interface" >/dev/null 2>&1; do _ri=$((_ri + 1)); done
        rm -f "$WAN_STATUS" 2>/dev/null || true
        ;;
    renew|bound)
        is_ipv4 "$ip" || exit 1
        mask="${subnet:-255.255.255.0}"
        is_ipv4 "$mask" || mask="255.255.255.0"
        gw="${router%% *}"
        [ -n "$gw" ] && ! is_ipv4 "$gw" && gw=""

        # On lease renewal with unchanged IP/mask/gw/dns, refresh status only (avoid route/NAT churn)
        if [ "$1" = "renew" ] && [ -r "$WAN_STATUS" ]; then
            prev_ip=""; prev_mask=""; prev_gw=""; prev_dns=""
            while IFS='=' read -r k v; do
                case "$k" in
                    WAN_IP) prev_ip="$v" ;;
                    WAN_MASK) prev_mask="$v" ;;
                    WAN_GW) prev_gw="$v" ;;
                    WAN_DNS) prev_dns="$v" ;;
                esac
            done < "$WAN_STATUS"
            if [ "$prev_ip" = "$ip" ] && [ "$prev_mask" = "$mask" ] && [ "$prev_gw" = "$gw" ] && [ "$prev_dns" = "$dns" ]; then
                write_status
                exit 0
            fi
        fi

        ifconfig "$interface" "$ip" netmask "$mask" up 2>/dev/null || true
        if [ -f /mnt/jffs2/router.conf ]; then
            mtu=$(awk -F '=' '$1=="WAN_MTU"{gsub(/[ \t\r]/,"",$2);print $2}' /mnt/jffs2/router.conf 2>/dev/null | tail -n 1)
            case "$mtu" in
                ''|*[!0-9]*) ;;
                *) [ "$mtu" -ge 576 ] && [ "$mtu" -le 1500 ] && ifconfig "$interface" mtu "$mtu" 2>/dev/null || true ;;
            esac
        fi
        if [ -n "$gw" ] && [ "$gw" != "0.0.0.0" ]; then
            _ri=0
            while [ "$_ri" -lt 16 ] && route del default >/dev/null 2>&1; do _ri=$((_ri + 1)); done
            route add default gw "$gw" dev "$interface" 2>/dev/null || true
        fi
        : > /tmp/resolv.conf.tmp.$$
        for d in $dns; do
            is_ipv4 "$d" && printf 'nameserver %s\n' "$d" >> /tmp/resolv.conf.tmp.$$
        done
        if [ ! -s /tmp/resolv.conf.tmp.$$ ]; then
            printf 'nameserver 1.1.1.1\nnameserver 8.8.8.8\n' > /tmp/resolv.conf.tmp.$$
        fi
        mv -f /tmp/resolv.conf.tmp.$$ /tmp/resolv.conf 2>/dev/null || true
        write_status
        [ -x /bin/router_apply.sh ] && /bin/router_apply.sh firewall >/dev/null 2>&1 || true
        if [ "$1" = "bound" ] && [ -x /bin/timesync.sh ]; then
            /bin/timesync.sh --once </dev/null >/dev/null 2>&1 &
        fi
        ;;
esac
exit 0
