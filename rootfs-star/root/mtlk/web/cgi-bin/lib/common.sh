# Shared helpers, validators, config/lock/proc utilities for router_ctl.cgi
# Target: BusyBox 1.8.1 ash (strict POSIX BRE compatibility)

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
    # BusyBox 1.8.1 tr misparses octal ranges as literal '-'; strip control chars in awk.
    awk '{
        gsub(/[\001-\010\013\014\016-\037\177]/, "")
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
        ''|*[!0-9.]*) return 1 ;;
        *.*.*.*.*) return 1 ;;
        [0-9]*.[0-9]*.[0-9]*.[0-9]*)
            _old_ifs="$IFS"
            IFS='.'
            set -- $1
            IFS="$_old_ifs"
            [ "$#" -eq 4 ] || return 1
            for _o in "$1" "$2" "$3" "$4"; do
                case "$_o" in
                    ''|0[0-9]*|*[!0-9]*) return 1 ;;
                esac
                [ "$_o" -ge 0 ] && [ "$_o" -le 255 ] || return 1
            done
            [ "$1" -ne 0 ] && [ "$1" -ne 127 ] && [ "$1" -lt 224 ] || return 1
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
