/*
 * net_forms.c -- Safe non-blocking GoAhead ASP and Form handlers for the
 *                WAP610N WebServer (networkBasic, wirelessBasic, wirelessTypeSet,
 *                and safe ASP getters).
 *
 * Strict C89 / GNU89 for GCC 3.4.6 ARM uClibc.
 */

#include "wap610n_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/stat.h>
#include "../mt_validation.h"
#include "../wireless.h"
#include "../wps.h"
#include "../management.h"
#include "../utils.h"

int safeAspWaitToRedirect(int eid, webs_t wp, int argc, char_t **argv)
{
	(void)eid;
	(void)argc;
	(void)argv;
	return websWrite(wp, T("%s"), (access("/var/old_web_pid", F_OK) == 0) ? T("1") : T("0"));
}

int safeAspGetWirelessChannel(int eid, webs_t wp, int argc, char_t **argv)
{
	char chStr[24];

	(void)eid;
	(void)argc;
	(void)argv;
	chStr[0] = '\0';
	websReadLiveWlanIoctl(NULL, 0, chStr, sizeof(chStr), NULL, 0, NULL, 0);
	if (chStr[0] == '\0') {
		MT_Get_Param("Channel", chStr, sizeof(chStr) - 1);
		chStr[sizeof(chStr) - 1] = '\0';
	}
	if (chStr[0] == '\0') {
		snprintf(chStr, sizeof(chStr), "0");
	}
	return websWrite(wp, T("%s"), chStr);
}

int safeAspGetBSSID(int eid, webs_t wp, int argc, char_t **argv)
{
	FILE *fp;
	char macStr[24];

	(void)eid;
	(void)argc;
	(void)argv;
	macStr[0] = '\0';
	/* Zero-fork ioctl read (immune to SIGCHLD=SIG_IGN popen/pclose issues) */
	websReadLiveWlanIoctl(NULL, 0, NULL, 0, NULL, 0, macStr, sizeof(macStr));
	if (macStr[0] == '\0' || strcmp(macStr, "00:00:00:00:00:00") == 0) {
		fp = fopen("/sys/class/net/wlan0/address", "r");
		if (fp != NULL) {
			if (fgets(macStr, sizeof(macStr), fp) != NULL) {
				size_t len = strlen(macStr);
				while (len > 0 && (macStr[len - 1] == '\n' || macStr[len - 1] == '\r')) {
					macStr[--len] = '\0';
				}
			}
			fclose(fp);
		}
	}
	if (macStr[0] == '\0') {
		snprintf(macStr, sizeof(macStr), "00:00:00:00:00:00");
	}
	return websWrite(wp, T("%s"), macStr);
}

int safeAspGetParamJs(int eid, webs_t wp, int argc, char_t **argv)
{
	char_t *paramName = NULL;
	char rawVal[256];
	char escVal[512];
	size_t i;
	size_t j = 0;

	(void)eid;
	if (ejArgs(argc, argv, T("%s"), &paramName) < 1 ||
	    paramName == NULL || paramName[0] == '\0') {
		return websWrite(wp, T(""));
	}
	memset(rawVal, 0, sizeof(rawVal));
	MT_Get_Param(paramName, rawVal, sizeof(rawVal) - 1);
	rawVal[sizeof(rawVal) - 1] = '\0';
	for (i = 0; rawVal[i] != '\0' && j + 7 < sizeof(escVal); i++) {
		unsigned char c = (unsigned char)rawVal[i];
		if (c == '\\' || c == '"' || c == '\'') {
			escVal[j++] = '\\';
			escVal[j++] = (char)c;
		} else if (c == '\r') {
			escVal[j++] = '\\';
			escVal[j++] = 'r';
		} else if (c == '\n') {
			escVal[j++] = '\\';
			escVal[j++] = 'n';
		} else if (c == '<') {
			memcpy(&escVal[j], "\\x3c", 4);
			j += 4;
		} else if (c == '>') {
			memcpy(&escVal[j], "\\x3e", 4);
			j += 4;
		} else if (c >= 0x20 && c != 0x7f) {
			escVal[j++] = (char)c;
		}
	}
	escVal[j] = '\0';
	return websWrite(wp, T("%s"), escVal);
}

void safeFormNetworkBasic(webs_t wp, char_t *path, char_t *query)
{
	char ipConfigMethod[16];
	char hostName[64];
	char lanIP[32];
	char lanSubnet[32];
	char gateway[32];
	char priDns[32];
	char secDns[32];
	char langSelection[16];
	char *paramNames[10];
	int paramCount;
	pid_t pid;

	(void)path;
	(void)query;

	if (checkLoadDefault() == 1) {
		websRedirect(wp, T("/admin/upgrade.asp"));
		return;
	}
	if (isWaitOtherProcessBusy() != 0) {
		websError(wp, 503, T("Another configuration operation is in progress"));
		return;
	}

	websCopyFormVar(wp, T("ipConfigMethod"), ipConfigMethod, sizeof(ipConfigMethod));
	websCopyFormVar(wp, T("hostName"), hostName, sizeof(hostName));
	websCopyFormVar(wp, T("lanIP"), lanIP, sizeof(lanIP));
	websCopyFormVar(wp, T("lanSubnet"), lanSubnet, sizeof(lanSubnet));
	websCopyFormVar(wp, T("gateway"), gateway, sizeof(gateway));
	websCopyFormVar(wp, T("priDns"), priDns, sizeof(priDns));
	websCopyFormVar(wp, T("secDns"), secDns, sizeof(secDns));
	websCopyFormVar(wp, T("langSelection"), langSelection, sizeof(langSelection));

	if ((strcmp(ipConfigMethod, "0") != 0 && strcmp(ipConfigMethod, "1") != 0) ||
	    !websIsValidHostName(hostName)) {
		websError(wp, 400, T("Invalid network configuration parameter"));
		return;
	}
	if (langSelection[0] != '\0' && !websIsValidIdentStr(langSelection, 1, 15)) {
		websError(wp, 400, T("Invalid language selection"));
		return;
	}
	if (strcmp(ipConfigMethod, "1") == 0) {
		if (!websIsValidIpv4(lanIP) || !websIsValidIpv4(lanSubnet)) {
			websError(wp, 400, T("Invalid static IP or subnet mask"));
			return;
		}
		if ((gateway[0] != '\0' && !websIsValidIpv4(gateway)) ||
		    (priDns[0] != '\0' && !websIsValidIpv4(priDns)) ||
		    (secDns[0] != '\0' && !websIsValidIpv4(secDns))) {
			websError(wp, 400, T("Invalid gateway or DNS address"));
			return;
		}
	} else {
		if ((lanIP[0] != '\0' && !websIsValidIpv4(lanIP)) ||
		    (lanSubnet[0] != '\0' && !websIsValidIpv4(lanSubnet)) ||
		    (gateway[0] != '\0' && !websIsValidIpv4(gateway)) ||
		    (priDns[0] != '\0' && !websIsValidIpv4(priDns)) ||
		    (secDns[0] != '\0' && !websIsValidIpv4(secDns))) {
			websError(wp, 400, T("Invalid network address parameter"));
			return;
		}
	}

	saveOldWebPid(getpid(), "sta_network.asp");
	setWaitOtherProcess(1);
	pid = fork();
	if (pid < 0) {
		setWaitOtherProcess(0);
		unlink("/var/old_web_pid");
		websError(wp, 500, T("Unable to save network settings"));
		return;
	}
	if (pid != 0) {
		websRedirect(wp, T("/wait_page.asp"));
		return;
	}

	websCloseInheritedFds();
	waitRedirectPage();
	stopWPS_PBC();

	paramCount = 0;
	MT_Set_Param("ip_config_method", ipConfigMethod, 1);
	paramNames[paramCount++] = "ip_config_method";
	MT_Set_Param("HostName", hostName, 1);
	paramNames[paramCount++] = "HostName";
	if (lanIP[0] != '\0') {
		MT_Set_Param("ip_lan", lanIP, 1);
		paramNames[paramCount++] = "ip_lan";
	}
	if (lanSubnet[0] != '\0') {
		MT_Set_Param("subnet_lan", lanSubnet, 1);
		paramNames[paramCount++] = "subnet_lan";
	}
	if (strcmp(ipConfigMethod, "1") == 0 && gateway[0] == '\0') {
		MT_Set_Param("default_gw", "0.0.0.0", 1);
		paramNames[paramCount++] = "default_gw";
	} else if (gateway[0] != '\0') {
		MT_Set_Param("default_gw", gateway, 1);
		paramNames[paramCount++] = "default_gw";
	}
	if (strcmp(ipConfigMethod, "1") == 0 && priDns[0] == '\0') {
		MT_Set_Param("DHCPDDNS1", "", 1);
		paramNames[paramCount++] = "DHCPDDNS1";
	} else if (priDns[0] != '\0') {
		MT_Set_Param("DHCPDDNS1", priDns, 1);
		paramNames[paramCount++] = "DHCPDDNS1";
	}
	if (strcmp(ipConfigMethod, "1") == 0 && secDns[0] == '\0') {
		MT_Set_Param("DHCPDDNS2", "", 1);
		paramNames[paramCount++] = "DHCPDDNS2";
	} else if (secDns[0] != '\0') {
		MT_Set_Param("DHCPDDNS2", secDns, 1);
		paramNames[paramCount++] = "DHCPDDNS2";
	}
	if (langSelection[0] != '\0') {
		MT_Set_Param("Language", langSelection, 1);
		paramNames[paramCount++] = "Language";
	}
	MT_Set_Param("auto_network_type", "0", 1);
	paramNames[paramCount++] = "auto_network_type";

	doSystem("if [ -x /bin/config_lock.sh ]; then /bin/config_lock.sh %d >/dev/null 2>&1 || exit 1; fi", (int)getpid());
	MT_WriteConfFiles(paramCount, paramNames);
	websPreserveCustomSysConfKeys();
	doSystem("cp -f /mnt/jffs2/sys.conf /tmp/sys.conf.tmp.$$ >/dev/null 2>&1 && chmod 600 /tmp/sys.conf.tmp.$$ >/dev/null 2>&1 && mv -f /tmp/sys.conf.tmp.$$ /tmp/sys.conf >/dev/null 2>&1 || rm -f /tmp/sys.conf.tmp.$$; "
	         "[ -s /mnt/jffs2/wlan0.conf ] && cp -f /mnt/jffs2/wlan0.conf /tmp/wlan0.conf.tmp.$$ >/dev/null 2>&1 && chmod 600 /tmp/wlan0.conf.tmp.$$ >/dev/null 2>&1 && mv -f /tmp/wlan0.conf.tmp.$$ /tmp/wlan0.conf >/dev/null 2>&1 || rm -f /tmp/wlan0.conf.tmp.$$; "
	         "if [ -x /bin/config_unlock.sh ]; then /bin/config_unlock.sh %d >/dev/null 2>&1; fi",
	         (int)getpid());
	submitToFlash();

	{
		FILE *hf = fopen("/etc/hostname", "w");
		if (hf != NULL) {
			fprintf(hf, "%s\n", hostName);
			fclose(hf);
			chmod("/etc/hostname", 0644);
		}
		doSystem("/bin/hostname -F /etc/hostname >/dev/null 2>&1");
	}

	{
		char rtMode[24];
		websReadKvFromFile("/mnt/jffs2/router.conf", "ROUTER_MODE", "bridge", rtMode, sizeof(rtMode));
		if (strcmp(rtMode, "router") == 0 || strcmp(rtMode, "wisp") == 0) {
			/* Router/WISP mode: update LAN bridge IP only; never kill WAN udhcpc or clobber WAN route/DNS */
			if (lanIP[0] != '\0' && lanSubnet[0] != '\0') {
				doSystem("ifconfig br0 %s netmask %s", lanIP, lanSubnet);
			}
			doSystem("[ -x /bin/router_apply.sh ] && /bin/router_apply.sh dhcp >/dev/null 2>&1");
		} else if (strcmp(ipConfigMethod, "0") == 0) {
			doSystem("killall udhcpd udhcpc >/dev/null 2>&1; /etc/udhcpc/dhcp.tcl startup &");
		} else {
			doSystem("killall udhcpc >/dev/null 2>&1");
			if (lanIP[0] != '\0' && lanSubnet[0] != '\0') {
				doSystem("ifconfig br0 %s netmask %s", lanIP, lanSubnet);
			}
			if (gateway[0] != '\0' && strcmp(gateway, "0.0.0.0") != 0 && strcmp(gateway, lanIP) != 0) {
				doSystem("route del default >/dev/null 2>&1; route add default gw %s dev br0", gateway);
			} else {
				doSystem("route del default dev br0 >/dev/null 2>&1");
			}
			{
				FILE *rf = fopen("/tmp/resolv.conf", "w");
				if (rf != NULL) {
					if (priDns[0] != '\0' && strcmp(priDns, "0.0.0.0") != 0 && strcmp(priDns, lanIP) != 0) {
						fprintf(rf, "nameserver %s\n", priDns);
					}
					if (secDns[0] != '\0' && strcmp(secDns, "0.0.0.0") != 0 && strcmp(secDns, lanIP) != 0) {
						fprintf(rf, "nameserver %s\n", secDns);
					}
					fclose(rf);
					chmod("/tmp/resolv.conf", 0644);
				}
			}
		}
	}

	startWPS_PBC();
	childFinishAndExit();
}

void safeFormWirelessBasic(webs_t wp, char_t *path, char_t *query)
{
	char netType[16];
	char nowMode[24];
	char essid[64];
	char freqBand[8];
	char country[16];
	char channel[16];
	char channelBonding[8];
	char upperLower[8];
	char bssid[32];
	char secMode[8];
	char wepKeyRaw[4][64];
	char wepKeyFmt[4][72];
	char defaultWEPKey[8];
	char wepKeyLen[16];
	char wepAuth[8];
	char wpaPersMode[8];
	char wpaPersEnc[8];
	char wpaPSK[128];
	char wpaEntMode[8];
	char wpaEntEnc[8];
	char wpaRadIP[32];
	char wpaRadPort[16];
	char wpaRadKey[64];
	char radRekey[16];
	char *paramNames[28];
	int paramCount;
	int i;
	int isApMode;
	pid_t pid;

	(void)path;
	(void)query;

	if (checkLoadDefault() == 1) {
		websRedirect(wp, T("/admin/upgrade.asp"));
		return;
	}
	if (isWaitOtherProcessBusy() != 0) {
		websError(wp, 503, T("Another configuration operation is in progress"));
		return;
	}

	memset(netType, 0, sizeof(netType));
	MT_Get_Param("network_type", netType, sizeof(netType) - 1);
	netType[sizeof(netType) - 1] = '\0';

	websCopyFormVar(wp, T("nowMode"), nowMode, sizeof(nowMode));
	websCopyFormVar(wp, T("submit_ESSID"), essid, sizeof(essid));
	websCopyFormVar(wp, T("frequencyBand"), freqBand, sizeof(freqBand));
	websCopyFormVar(wp, T("country"), country, sizeof(country));
	websCopyFormVar(wp, T("channel"), channel, sizeof(channel));
	websCopyFormVar(wp, T("channelBounding"), channelBonding, sizeof(channelBonding));
	websCopyFormVar(wp, T("upperLower"), upperLower, sizeof(upperLower));
	websCopyFormVar(wp, T("BSSID"), bssid, sizeof(bssid));
	websCopyFormVar(wp, T("securityMode"), secMode, sizeof(secMode));
	websCopyFormVar(wp, T("WEPKey0"), wepKeyRaw[0], sizeof(wepKeyRaw[0]));
	websCopyFormVar(wp, T("WEPKey1"), wepKeyRaw[1], sizeof(wepKeyRaw[1]));
	websCopyFormVar(wp, T("WEPKey2"), wepKeyRaw[2], sizeof(wepKeyRaw[2]));
	websCopyFormVar(wp, T("WEPKey3"), wepKeyRaw[3], sizeof(wepKeyRaw[3]));
	websCopyFormVar(wp, T("defaultWEPKey"), defaultWEPKey, sizeof(defaultWEPKey));
	websCopyFormVar(wp, T("WEPKeyLength"), wepKeyLen, sizeof(wepKeyLen));
	websCopyFormVar(wp, T("WEPAuth"), wepAuth, sizeof(wepAuth));
	websCopyFormVar(wp, T("WPAPersonalMode"), wpaPersMode, sizeof(wpaPersMode));
	websCopyFormVar(wp, T("WPAPersonalEncryption"), wpaPersEnc, sizeof(wpaPersEnc));
	websCopyFormVar(wp, T("WPAPSK"), wpaPSK, sizeof(wpaPSK));
	websCopyFormVar(wp, T("WPAEnterpriseMode"), wpaEntMode, sizeof(wpaEntMode));
	websCopyFormVar(wp, T("WPAEnterpriseEncryption"), wpaEntEnc, sizeof(wpaEntEnc));
	websCopyFormVar(wp, T("WPARadiusIP"), wpaRadIP, sizeof(wpaRadIP));
	websCopyFormVar(wp, T("WPARadiusPort"), wpaRadPort, sizeof(wpaRadPort));
	websCopyFormVar(wp, T("WPARadiusKey"), wpaRadKey, sizeof(wpaRadKey));
	websCopyFormVar(wp, T("RadiusReKeyInterval"), radRekey, sizeof(radRekey));

	if ((essid[0] != '\0' && !websIsSafeConfigText(essid, 32)) ||
	    (bssid[0] != '\0' && !websIsValidMacAddr(bssid)) ||
	    (freqBand[0] != '\0' && !websIsValidDigitsRange(freqBand, 0, 2)) ||
	    (country[0] != '\0' && !websIsValidIdentStr(country, 1, 8)) ||
	    (channel[0] != '\0' && !websIsValidDigitsRange(channel, 0, 196)) ||
	    (channelBonding[0] != '\0' && !websIsValidDigitsRange(channelBonding, 0, 1)) ||
	    (upperLower[0] != '\0' && !websIsValidDigitsRange(upperLower, 0, 1)) ||
	    (secMode[0] != '\0' && !websIsValidDigitsRange(secMode, 0, 5)) ||
	    (wpaPSK[0] != '\0' && !websIsSafeConfigText(wpaPSK, 64)) ||
	    (wpaRadIP[0] != '\0' && !websIsValidIpv4(wpaRadIP)) ||
	    (wpaRadKey[0] != '\0' && !websIsSafeConfigText(wpaRadKey, 63))) {
		websError(wp, 400, T("Invalid wireless configuration parameter"));
		return;
	}
	for (i = 0; i < 4; i++) {
		if (wepKeyRaw[i][0] != '\0' && !websIsSafeConfigText(wepKeyRaw[i], 32)) {
			websError(wp, 400, T("Invalid WEP key"));
			return;
		}
	}
	if ((defaultWEPKey[0] != '\0' && !websIsValidDigitsRange(defaultWEPKey, 0, 3)) ||
	    (wepKeyLen[0] != '\0' && !websIsValidDigitsRange(wepKeyLen, 0, 128)) ||
	    (wepAuth[0] != '\0' && !websIsValidDigitsRange(wepAuth, 0, 3)) ||
	    (wpaPersMode[0] != '\0' && !websIsValidDigitsRange(wpaPersMode, 0, 4)) ||
	    (wpaPersEnc[0] != '\0' && !websIsValidDigitsRange(wpaPersEnc, 0, 4)) ||
	    (wpaEntMode[0] != '\0' && !websIsValidDigitsRange(wpaEntMode, 0, 4)) ||
	    (wpaEntEnc[0] != '\0' && !websIsValidDigitsRange(wpaEntEnc, 0, 4)) ||
	    (wpaRadPort[0] != '\0' && !websIsValidDigitsRange(wpaRadPort, 1, 65535)) ||
	    (radRekey[0] != '\0' && !websIsValidDigitsRange(radRekey, 0, 86400))) {
		websError(wp, 400, T("Invalid wireless numeric parameter"));
		return;
	}

	isApMode = (atoi(netType) == 2 || strcmp(nowMode, "apMode") == 0) ? 1 : 0;

	saveOldWebPid(getpid(), "wireless_basic.asp");
	setWaitOtherProcess(1);
	pid = fork();
	if (pid < 0) {
		setWaitOtherProcess(0);
		unlink("/var/old_web_pid");
		websError(wp, 500, T("Unable to save wireless settings"));
		return;
	}
	if (pid != 0) {
		websRedirect(wp, T("/wait_page.asp"));
		return;
	}

	websCloseInheritedFds();
	waitRedirectPage();
	stopWPS_PBC();

	paramCount = 0;
	if (essid[0] != '\0') {
		MT_Set_Param("NonProc_ESSID", essid, 1);
		paramNames[paramCount++] = "NonProc_ESSID";
		MT_Set_Param("Wildcard_ESSID", essid, 1);
		paramNames[paramCount++] = "Wildcard_ESSID";
	}
	if (!isApMode && bssid[0] != '\0') {
		MT_Set_Param("BSSID", bssid, 1);
		paramNames[paramCount++] = "BSSID";
	}
	if (freqBand[0] != '\0') {
		MT_Set_Param("FrequencyBand", freqBand, 1);
		paramNames[paramCount++] = "FrequencyBand";
		if (strcmp(freqBand, "0") == 0) {
			MT_Set_Param("NetworkMode", "14", 1);
			paramNames[paramCount++] = "NetworkMode";
		} else if (strcmp(freqBand, "1") == 0) {
			MT_Set_Param("NetworkMode", "23", 1);
			paramNames[paramCount++] = "NetworkMode";
		}
	}
	if (country[0] != '\0') {
		MT_Set_Param("Country", country, 1);
		paramNames[paramCount++] = "Country";
	}
	if (channel[0] != '\0') {
		MT_Set_Param("Channel", channel, 1);
		paramNames[paramCount++] = "Channel";
	}
	if (channelBonding[0] != '\0') {
		MT_Set_Param("ChannelBonding", channelBonding, 1);
		paramNames[paramCount++] = "ChannelBonding";
		MT_Set_Param("IsHTEnabled", "1", 1);
		paramNames[paramCount++] = "IsHTEnabled";
	}
	if (upperLower[0] != '\0') {
		MT_Set_Param("UpperLowerChannelBonding", upperLower, 1);
		paramNames[paramCount++] = "UpperLowerChannelBonding";
	}

	if (secMode[0] != '\0') {
		MT_Set_Param("NonProcSecurityMode", secMode, 1);
		paramNames[paramCount++] = "NonProcSecurityMode";

		if (strcmp(secMode, "2") == 0) {
			static char * const wepParamNames[4] = {
				"WepKeys_DefaultKey0",
				"WepKeys_DefaultKey1",
				"WepKeys_DefaultKey2",
				"WepKeys_DefaultKey3"
			};
			for (i = 0; i < 4; i++) {
				websFormatWepKeyParam(wepKeyRaw[i], wepKeyFmt[i], sizeof(wepKeyFmt[i]));
				if (wepKeyFmt[i][0] != '\0') {
					MT_Set_Param(wepParamNames[i], wepKeyFmt[i], 1);
					paramNames[paramCount++] = wepParamNames[i];
				}
			}
			if (defaultWEPKey[0] != '\0') {
				MT_Set_Param("WepTxKeyIdx", defaultWEPKey, 1);
				paramNames[paramCount++] = "WepTxKeyIdx";
			}
			if (wepKeyLen[0] != '\0') {
				MT_Set_Param("NonProc_WepKeyLength", wepKeyLen, 1);
				paramNames[paramCount++] = "NonProc_WepKeyLength";
			}
			if (wepAuth[0] != '\0') {
				MT_Set_Param("NonProc_Authentication", wepAuth, 1);
				paramNames[paramCount++] = "NonProc_Authentication";
				MT_Set_Param("Authentication", wepAuth, 1);
				paramNames[paramCount++] = "Authentication";
			}
			MT_Set_Param("WepEncryption", "1", 1);
			paramNames[paramCount++] = "WepEncryption";
		} else {
			MT_Set_Param("WepEncryption", "0", 1);
			paramNames[paramCount++] = "WepEncryption";
			MT_Set_Param("Authentication", "0", 1);
			paramNames[paramCount++] = "Authentication";
		}

		if (strcmp(secMode, "3") == 0) {
			if (wpaPersMode[0] == '\0') {
				snprintf(wpaPersMode, sizeof(wpaPersMode),
					(strcmp(wpaPersEnc, "2") == 0) ? "3" : "2");
			}
			MT_Set_Param("NonProc_WPA_Personal_Mode", wpaPersMode, 1);
			paramNames[paramCount++] = "NonProc_WPA_Personal_Mode";
			if (wpaPersEnc[0] != '\0') {
				MT_Set_Param("NonProc_WPA_Personal_Encapsulation", wpaPersEnc, 1);
				paramNames[paramCount++] = "NonProc_WPA_Personal_Encapsulation";
			}
			if (wpaPSK[0] != '\0') {
				MT_Set_Param("NonProc_WPA_Personal_PSK", wpaPSK, 1);
				paramNames[paramCount++] = "NonProc_WPA_Personal_PSK";
			}
		} else if (strcmp(secMode, "4") == 0) {
			if (wpaEntMode[0] != '\0') {
				MT_Set_Param("NonProc_WPA_Enterprise_Mode", wpaEntMode, 1);
				paramNames[paramCount++] = "NonProc_WPA_Enterprise_Mode";
			}
			if (wpaEntEnc[0] != '\0') {
				MT_Set_Param("NonProc_WPA_Enterprise_Encapsulation", wpaEntEnc, 1);
				paramNames[paramCount++] = "NonProc_WPA_Enterprise_Encapsulation";
			}
			if (wpaRadIP[0] != '\0') {
				MT_Set_Param("NonProc_WPA_Enterprise_Radius_IP", wpaRadIP, 1);
				paramNames[paramCount++] = "NonProc_WPA_Enterprise_Radius_IP";
			}
			if (wpaRadPort[0] != '\0') {
				MT_Set_Param("NonProc_WPA_Enterprise_Radius_Port", wpaRadPort, 1);
				paramNames[paramCount++] = "NonProc_WPA_Enterprise_Radius_Port";
			}
			if (wpaRadKey[0] != '\0') {
				MT_Set_Param("NonProc_WPA_Enterprise_Radius_Key", wpaRadKey, 1);
				paramNames[paramCount++] = "NonProc_WPA_Enterprise_Radius_Key";
			}
			if (radRekey[0] != '\0') {
				MT_Set_Param("NonProc_WPA_Enterprise_Radius_ReKey_Interval", radRekey, 1);
				paramNames[paramCount++] = "NonProc_WPA_Enterprise_Radius_ReKey_Interval";
			}
		}
	}

	MT_Set_Param("unconfigured", "0", 1);
	paramNames[paramCount++] = "unconfigured";
	MT_Set_Param("forceWlanDisconnect", "0", 1);
	paramNames[paramCount++] = "forceWlanDisconnect";
	if (country[0] != '\0') {
		MT_Set_Param("EEPROMCountryValid", "1", 1);
		paramNames[paramCount++] = "EEPROMCountryValid";
	}

	doSystem("if [ -x /bin/config_lock.sh ]; then /bin/config_lock.sh %d >/dev/null 2>&1 || exit 1; fi", (int)getpid());
	MT_WriteConfFiles(paramCount, paramNames);
	websPreserveCustomSysConfKeys();
	doSystem("[ -s /mnt/jffs2/sys.conf ] && cp -f /mnt/jffs2/sys.conf /tmp/sys.conf.tmp.$$ >/dev/null 2>&1 && chmod 600 /tmp/sys.conf.tmp.$$ >/dev/null 2>&1 && mv -f /tmp/sys.conf.tmp.$$ /tmp/sys.conf >/dev/null 2>&1 || rm -f /tmp/sys.conf.tmp.$$; "
	         "cp -f /mnt/jffs2/wlan0.conf /tmp/wlan0.conf.tmp.$$ >/dev/null 2>&1 && chmod 600 /tmp/wlan0.conf.tmp.$$ >/dev/null 2>&1 && mv -f /tmp/wlan0.conf.tmp.$$ /tmp/wlan0.conf >/dev/null 2>&1 || rm -f /tmp/wlan0.conf.tmp.$$; "
	         "if [ -x /bin/config_unlock.sh ]; then /bin/config_unlock.sh %d >/dev/null 2>&1; fi",
	         (int)getpid());
	submitToFlash();

	if (isApMode) {
		int needBounce = (country[0] != '\0' || freqBand[0] != '\0' ||
		                  channelBonding[0] != '\0' || upperLower[0] != '\0' ||
		                  channel[0] != '\0') ? 1 : 0;
		if (needBounce) {
			doSystem("/sbin/ifconfig wlan0 down >/dev/null 2>&1");
		}
		if (country[0] != '\0') {
			FILE *pf = fopen("/proc/sys/dev/mtlk/wlan0/Country", "w");
			if (pf != NULL) {
				fprintf(pf, "%s\n", country);
				fclose(pf);
			}
			doSystem("/root/mtlk/etc/mtpriv wlan0 Country %s >/dev/null 2>&1", country);
		}
		if (freqBand[0] != '\0') {
			doSystem("/root/mtlk/etc/mtpriv wlan0 FrequencyBand %s >/dev/null 2>&1", freqBand);
		}
		if (channelBonding[0] != '\0') {
			FILE *pf = fopen("/proc/sys/dev/mtlk/wlan0/ChannelBonding", "w");
			if (pf != NULL) {
				fprintf(pf, "%s\n", channelBonding);
				fclose(pf);
			}
			doSystem("/root/mtlk/etc/mtpriv wlan0 ChannelBonding %s >/dev/null 2>&1", channelBonding);
		}
		if (upperLower[0] != '\0') {
			FILE *pf = fopen("/proc/sys/dev/mtlk/wlan0/UpperLowerChannelBonding", "w");
			if (pf != NULL) {
				fprintf(pf, "%s\n", upperLower);
				fclose(pf);
			}
			doSystem("/root/mtlk/etc/mtpriv wlan0 UpperLowerChannelBonding %s >/dev/null 2>&1", upperLower);
		}
		if (channel[0] != '\0') {
			if (strcmp(channel, "0") == 0) {
				doSystem("/sbin/iwconfig wlan0 channel auto >/dev/null 2>&1");
			} else {
				doSystem("/sbin/iwconfig wlan0 channel %s >/dev/null 2>&1", channel);
			}
		}
		if (needBounce) {
			doSystem("/sbin/ifconfig wlan0 up >/dev/null 2>&1");
		}
	} else if (country[0] != '\0') {
		FILE *pf = fopen("/proc/sys/dev/mtlk/wlan0/Country", "w");
		if (pf != NULL) {
			fprintf(pf, "%s\n", country);
			fclose(pf);
		}
		doSystem("/root/mtlk/etc/mtpriv wlan0 Country %s >/dev/null 2>&1", country);
	}
	doSystem("cd /root/mtlk/web/ && /root/mtlk/web/init_security.sh reactivate >/dev/null 2>&1");
	startWPS_PBC();
	childFinishAndExit();
}

/* Safe non-blocking form overrides to eliminate legacy U-Media blocking bugs */
void safeFormWirelessTypeSet(webs_t wp, char_t *path, char_t *query)
{
	char_t *cfgType = websGetVar(wp, T("wirelessConfigType"), T("manual"));

	(void)path;
	(void)query;
	if (cfgType == NULL || (strcmp(cfgType, "manual") != 0 && strcmp(cfgType, "wps") != 0)) {
		websError(wp, 400, T("Invalid wireless configuration type"));
		return;
	}
	MT_Set_Param("wirelessConfigType", cfgType, 1);
	websRedirect(wp, T("/wireless/security.asp"));
}
