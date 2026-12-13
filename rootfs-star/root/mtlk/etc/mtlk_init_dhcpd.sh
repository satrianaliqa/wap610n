#!/bin/sh
[ -r /lib/wap610n_conf.sh ] && . /lib/wap610n_conf.sh
DHCPD_CONFIG_STRING=

DHCP_START_ADDRESS=$(wap_conf_get_file /tmp/sys.conf DHCPDStartAddress "")
DHCP_END_ADDRESS=$(wap_conf_get_file /tmp/sys.conf DHCPDEndAddress "")
DHCP_DNS1_ADDRESS=$(wap_conf_get_file /tmp/sys.conf DHCPDDNS1 "")
DHCP_DNS2_ADDRESS=$(wap_conf_get_file /tmp/sys.conf DHCPDDNS2 "")
DHCP_DNS3_ADDRESS=$(wap_conf_get_file /tmp/sys.conf DHCPDDNS3 "")
DHCP_IP_LAN=$(wap_conf_get_file /tmp/sys.conf ip_lan "192.168.1.1")
DHCP_SUBNET=$(wap_conf_get_file /tmp/sys.conf DHCPDSubnet "")
DHCP_WINS=$(wap_conf_get_file /tmp/sys.conf DHCPDWINS "")
DHCP_DOMAIN=$(wap_conf_get_file /tmp/sys.conf DHCPDDomain "")
DHCP_LEASETIME=$(wap_conf_get_file /tmp/sys.conf DHCPDLeaseTime "")
DHCP_GATEWAY=$(wap_conf_get_file /tmp/sys.conf default_gw "")
ROUTER_MODE=$(wap_conf_get_file /mnt/jffs2/router.conf ROUTER_MODE "bridge")
if [ "$ROUTER_MODE" = "router" ] || [ "$ROUTER_MODE" = "wisp" ] || [ -z "$DHCP_GATEWAY" ] || [ "$DHCP_GATEWAY" = "0.0.0.0" ]; then
	DHCP_GATEWAY=$DHCP_IP_LAN
fi

if [ -n "$DHCP_START_ADDRESS" ]
then
	DHCPD_CONFIG_STRING="$DHCPD_CONFIG_STRING start $DHCP_START_ADDRESS"
fi

if [ -n "$DHCP_END_ADDRESS" ]
then
	DHCPD_CONFIG_STRING="$DHCPD_CONFIG_STRING end $DHCP_END_ADDRESS"
fi

DHCP_DNS_COUNT=0
for dns_addr in "$DHCP_DNS1_ADDRESS" "$DHCP_DNS2_ADDRESS" "$DHCP_DNS3_ADDRESS"; do
	if [ -n "$dns_addr" ] && [ "$dns_addr" != "0.0.0.0" ] && [ "$dns_addr" != "$DHCP_IP_LAN" ]; then
		DHCPD_CONFIG_STRING="$DHCPD_CONFIG_STRING dns $dns_addr"
		DHCP_DNS_COUNT=1
	fi
done
if [ "$DHCP_DNS_COUNT" = "0" ]; then
	DHCPD_CONFIG_STRING="$DHCPD_CONFIG_STRING dns 1.1.1.1 dns 8.8.8.8"
fi

if [ -n "$DHCP_SUBNET" ]
then
	DHCPD_CONFIG_STRING="$DHCPD_CONFIG_STRING subnet $DHCP_SUBNET"
fi

if [ -n "$DHCP_WINS" ]
then
	DHCPD_CONFIG_STRING="$DHCPD_CONFIG_STRING wins $DHCP_WINS"
fi

if [ -n "$DHCP_DOMAIN" ]
then
	DHCPD_CONFIG_STRING="$DHCPD_CONFIG_STRING domain $DHCP_DOMAIN"
fi

if [ -n "$DHCP_LEASETIME" ]
then
	DHCPD_CONFIG_STRING="$DHCPD_CONFIG_STRING lease $DHCP_LEASETIME"
fi


if [ -n "$DHCP_GATEWAY" ]
then
	DHCPD_CONFIG_STRING="$DHCPD_CONFIG_STRING gw $DHCP_GATEWAY"
fi

/etc/udhcpd/udhcpdconf.tcl /etc/udhcpd/udhcpd.conf $DHCPD_CONFIG_STRING

# Append persistent DHCP static leases (/mnt/jffs2/dhcp_static.conf: MAC|IP|HOST)
if [ -s /mnt/jffs2/dhcp_static.conf ] && [ -f /tmp/udhcpd.conf ]; then
	while IFS='|' read -r s_mac s_ip s_host || [ -n "$s_mac" ]; do
		_wap_trim_into "$s_mac"
		s_mac="$_WAP_T"
		case "$s_mac" in ''|\#*) continue ;; esac
		_wap_trim_into "$s_ip"
		s_ip="$_WAP_T"
		case "$s_mac" in
			*[A-F]*) s_mac=$(printf '%s' "$s_mac" | tr 'A-F' 'a-f') ;;
		esac
		case "$s_mac" in
			[0-9a-f][0-9a-f]:[0-9a-f][0-9a-f]:[0-9a-f][0-9a-f]:[0-9a-f][0-9a-f]:[0-9a-f][0-9a-f]:[0-9a-f][0-9a-f])
				case "$s_ip" in
					[0-9]*.[0-9]*.[0-9]*.[0-9]*)
						printf 'static_lease %s %s\n' "$s_mac" "$s_ip" >> /tmp/udhcpd.conf
						;;
				esac
				;;
		esac
	done < /mnt/jffs2/dhcp_static.conf
fi

