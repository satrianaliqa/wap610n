#!/bin/sh
# Unified Hardened Router Control CGI Dispatcher for Cisco Linksys WAP610N
# Lazy-loads domain handlers from cgi-bin/lib/*.sh on demand (BusyBox 1.8.1 ash)

JFFS="/mnt/jffs2"
set -f
[ -r /lib/wap610n_conf.sh ] && . /lib/wap610n_conf.sh

CGI_DIR="${0%/*}"
[ "$CGI_DIR" = "$0" ] && CGI_DIR="."
CGI_LIB="$CGI_DIR/lib"
[ -d "$CGI_LIB" ] || CGI_LIB="/root/mtlk/web/cgi-bin/lib"
. "$CGI_LIB/common.sh"

# Authenticate request fail-closed
if [ -n "$HTTP_AUTHORIZATION" ]; then
    ADMIN_USER=$(wap_admin_user)
    ADMIN_PASS=$(wap_admin_pass)
    AUTH_IN=$(printf '%s' "$HTTP_AUTHORIZATION" | sed 's/^[Bb]asic //')
    EXPECTED_AUTH=$(printf '%s' "${ADMIN_USER}:$ADMIN_PASS" | uuencode -m - 2>/dev/null | sed '1d;$d' | tr -d '\r\n')
    if [ -z "$ADMIN_PASS" ] || [ -z "$EXPECTED_AUTH" ] || [ "$AUTH_IN" != "$EXPECTED_AUTH" ]; then
        echo "Status: 401 Unauthorized"
        echo "Content-Type: application/json"
        echo ""
        echo '{"status":"error","message":"Unauthorized"}'
        exit 0
    fi
elif [ -z "$REMOTE_USER" ]; then
    echo "Status: 401 Unauthorized"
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

# Strictly read-only GET handler (lazy-loads state.sh only)
if [ "$REQUEST_METHOD" = "GET" ]; then
    case "$QUERY" in
        ""|action=state*|state)
            . "$CGI_LIB/state.sh"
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
P_BAND="" P_ESSID="" P_SEC="" P_PSK="" P_IPCFG="" P_IP="" P_GW="" P_BSSID=""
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
        bssid) P_BSSID="$sl" ;;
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

trap 'unlock_cfg' 0
trap 'exit 130' 1 2 15

# Lazy-load only the matching domain module for POST actions
case "$P_ACTION" in
    opmode|quick_setup|router_mode|wan_action|firewall|dhcp_action|dhcp_server|routes|vlan)
        . "$CGI_LIB/network.sh"
        "handle_${P_ACTION}"
        ;;
    wlan_acl|wlan_rf)
        . "$CGI_LIB/wireless.sh"
        "handle_${P_ACTION}"
        ;;
    qos|ddns|watchdog|wol)
        . "$CGI_LIB/services.sh"
        "handle_${P_ACTION}"
        ;;
    tz|timesync|led|ssh_keys|rc_local)
        . "$CGI_LIB/system.sh"
        "handle_${P_ACTION}"
        ;;
    *)
        json_error "Unsupported action"
        ;;
esac
