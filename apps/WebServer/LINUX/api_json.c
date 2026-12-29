/*
 * api_json.c -- Zero-fork C89 JSON telemetry endpoints (/api/status.json,
 *               /api/config.json, /api/wmm.json, /api/clients.json,
 *               /api/wifi.json, /api/state.json) and live wireless/network
 *               ioctl/procfs readers for the WAP610N GoAhead WebServer.
 *
 * Strict C89 / GNU89 for GCC 3.4.6 ARM uClibc.
 */

#include "wap610n_internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <ctype.h>
#include <dirent.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include "../mt_validation.h"
#include "../utils.h"

/**************************** JSON & Buffer Helpers ***************************/

static size_t validUtf8Len(const unsigned char *s)
{
	unsigned char c0 = s[0];
	if (c0 < 0x80) {
		return 1;
	}
	if ((c0 & 0xE0) == 0xC0 && c0 >= 0xC2 && (s[1] & 0xC0) == 0x80) {
		return 2;
	}
	if ((c0 & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
		return 3;
	}
	if ((c0 & 0xF8) == 0xF0 && c0 <= 0xF4 &&
	    (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
		return 4;
	}
	return 0;
}

static void jsonEscapeCopy(char *dst, size_t dstSize, const char *src)
{
	size_t i = 0;
	const unsigned char *p;

	if (dstSize == 0) {
		return;
	}
	if (src == NULL) {
		dst[0] = '\0';
		return;
	}
	p = (const unsigned char *)src;
	while (*p != '\0' && i + 2 < dstSize) {
		unsigned char c = *p;
		if (c == '\"' || c == '\\') {
			dst[i++] = '\\';
			dst[i++] = (char)c;
			p++;
		} else if (c == '\b') {
			dst[i++] = '\\';
			dst[i++] = 'b';
			p++;
		} else if (c == '\f') {
			dst[i++] = '\\';
			dst[i++] = 'f';
			p++;
		} else if (c == '\t') {
			dst[i++] = '\\';
			dst[i++] = 't';
			p++;
		} else if (c == '\r') {
			dst[i++] = '\\';
			dst[i++] = 'r';
			p++;
		} else if (c == '\n') {
			dst[i++] = '\\';
			dst[i++] = 'n';
			p++;
		} else if (c >= 0x20 && c < 0x7f) {
			dst[i++] = (char)c;
			p++;
		} else if (c >= 0x80) {
			size_t ul = validUtf8Len(p);
			if (ul > 0 && i + ul < dstSize) {
				memcpy(dst + i, p, ul);
				i += ul;
				p += ul;
			} else if (ul == 0) {
				dst[i++] = '?';
				p++;
			} else {
				break;
			}
		} else {
			p++;
		}
	}
	dst[i] = '\0';
}

static void sendJsonResponse(webs_t wp, int status, const char *body)
{
	size_t bodyLen = strlen(body);
	const char *statusText = "OK";

	if (status == 404) {
		statusText = "Not Found";
	} else if (status == 500) {
		statusText = "Internal Server Error";
	} else if (status != 200) {
		statusText = "Error";
	}
	wp->flags &= ~WEBS_KEEP_ALIVE;
	websWrite(wp, T("HTTP/1.0 %d %s\r\n"), status, statusText);
	websWrite(wp, T("Server: %s\r\n"), WEBS_NAME);
	websWrite(wp, T("Connection: close\r\n"));
	websWrite(wp, T("Cache-Control: no-store\r\n"));
	websWrite(wp, T("Content-Type: application/json\r\n"));
	websWrite(wp, T("Content-Length: %lu\r\n\r\n"), (unsigned long)bodyLen);
	websWriteBlock(wp, (char_t *)body, (int)bodyLen);
	websDone(wp, status);
}

static void getParamEsc(const char *name, char *escOut, size_t escSize)
{
	char raw[256];

	if (escOut == NULL || escSize == 0) {
		return;
	}
	escOut[0] = '\0';
	if (name == NULL || name[0] == '\0') {
		return;
	}
	memset(raw, 0, sizeof(raw));
	MT_Get_Param((char *)name, raw, sizeof(raw) - 1);
	raw[sizeof(raw) - 1] = '\0';
	jsonEscapeCopy(escOut, escSize, raw);
}

static size_t jsonAppend(char *buf, size_t bufSize, size_t pos, const char *fmt, ...)
{
	va_list ap;
	int n;

	if (buf == NULL || bufSize == 0 || pos >= bufSize - 1) {
		return (bufSize > 0) ? (bufSize - 1) : 0;
	}
	va_start(ap, fmt);
	n = vsnprintf(buf + pos, bufSize - pos, fmt, ap);
	va_end(ap);
	if (n < 0) {
		return pos;
	}
	if ((size_t)n >= bufSize - pos) {
		return bufSize - 1;
	}
	return pos + (size_t)n;
}

typedef struct {
	char *data;
	size_t len;
	size_t cap;
	int oom;
} api_dynbuf_t;

static void dynInit(api_dynbuf_t *db, size_t initCap)
{
	db->data = (char *)malloc(initCap);
	db->len = 0;
	db->cap = (db->data != NULL) ? initCap : 0;
	db->oom = (db->data == NULL) ? 1 : 0;
	if (db->data != NULL) {
		db->data[0] = '\0';
	}
}

static int dynEnsure(api_dynbuf_t *db, size_t extra)
{
	size_t need;
	size_t newCap;
	char *nb;

	if (db->oom) {
		return 0;
	}
	if (extra > ((size_t)-1) - db->len - 1) {
		db->oom = 1;
		return 0;
	}
	need = db->len + extra + 1;
	if (need <= db->cap) {
		return 1;
	}
	newCap = db->cap ? db->cap : 4096;
	while (newCap < need) {
		if (newCap > 262144) {
			db->oom = 1;
			return 0;
		}
		newCap *= 2;
	}
	nb = (char *)realloc(db->data, newCap);
	if (nb == NULL) {
		db->oom = 1;
		return 0;
	}
	db->data = nb;
	db->cap = newCap;
	return 1;
}

static void dynAppendRaw(api_dynbuf_t *db, const char *s, size_t n)
{
	if (n == 0 || !dynEnsure(db, n)) {
		return;
	}
	memcpy(db->data + db->len, s, n);
	db->len += n;
	db->data[db->len] = '\0';
}

#define DYN_LIT(db, lit) dynAppendRaw((db), (lit), sizeof(lit) - 1)

static void dynAppendFmt(api_dynbuf_t *db, const char *fmt, ...)
{
	va_list ap;
	int n;
	size_t avail;

	if (db->oom) {
		return;
	}
	avail = db->cap - db->len;
	va_start(ap, fmt);
	n = vsnprintf(db->data + db->len, avail, fmt, ap);
	va_end(ap);
	if (n < 0) {
		return;
	}
	if ((size_t)n >= avail) {
		if (!dynEnsure(db, (size_t)n + 1)) {
			return;
		}
		avail = db->cap - db->len;
		va_start(ap, fmt);
		n = vsnprintf(db->data + db->len, avail, fmt, ap);
		va_end(ap);
		if (n < 0 || (size_t)n >= avail) {
			return;
		}
	}
	db->len += (size_t)n;
}

static void dynAppendJsonStr(api_dynbuf_t *db, const char *s)
{
	const unsigned char *p;
	const unsigned char *runStart;

	dynAppendRaw(db, "\"", 1);
	if (s != NULL) {
		p = (const unsigned char *)s;
		runStart = p;
		while (*p != '\0' && !db->oom) {
			unsigned char c = *p;
			if (c >= 0x20 && c < 0x7f && c != '\"' && c != '\\') {
				p++;
				continue;
			}
			if (p > runStart) {
				dynAppendRaw(db, (const char *)runStart, (size_t)(p - runStart));
			}
			if (c == '\"') {
				dynAppendRaw(db, "\\\"", 2);
				p++;
			} else if (c == '\\') {
				dynAppendRaw(db, "\\\\", 2);
				p++;
			} else if (c == '\b') {
				dynAppendRaw(db, "\\b", 2);
				p++;
			} else if (c == '\f') {
				dynAppendRaw(db, "\\f", 2);
				p++;
			} else if (c == '\t') {
				dynAppendRaw(db, "\\t", 2);
				p++;
			} else if (c == '\r') {
				dynAppendRaw(db, "\\r", 2);
				p++;
			} else if (c == '\n') {
				dynAppendRaw(db, "\\n", 2);
				p++;
			} else if (c >= 0x80) {
				size_t ul = validUtf8Len(p);
				if (ul > 0) {
					dynAppendRaw(db, (const char *)p, ul);
					p += ul;
				} else {
					dynAppendRaw(db, "?", 1);
					p++;
				}
			} else {
				p++;
			}
			runStart = p;
		}
		if (p > runStart && !db->oom) {
			dynAppendRaw(db, (const char *)runStart, (size_t)(p - runStart));
		}
	}
	dynAppendRaw(db, "\"", 1);
}

/******************* Live Wireless / Network / Procfs Readers *****************/

typedef struct {
	unsigned char mac_addr[6];
	unsigned char port_no;
	unsigned char is_local;
	unsigned int ageing_timer_value;
	unsigned int unused;
} api_br_fdb_t;

typedef struct {
	char ip[20];
	char mac[20];
} api_arp_entry_t;

typedef struct {
	unsigned char chaddr[16];
	unsigned int yiaddr;
	unsigned int expires;
} api_dhcp_lease_t;

#define API_SIOCGIWFREQ  0x8B05
#define API_SIOCGIWAP    0x8B15
#define API_SIOCGIWESSID 0x8B1B
#define API_SIOCGIWRTS   0x8B23

struct api_iw_point {
	void *pointer;
	unsigned short length;
	unsigned short flags;
};

struct api_iw_param {
	int value;
	unsigned char fixed;
	unsigned char disabled;
	unsigned short flags;
};

struct api_iw_freq {
	int m;
	short e;
	unsigned char i;
	unsigned char flags;
};

struct api_iwreq {
	char if_name[IFNAMSIZ];
	union {
		struct api_iw_point essid;
		struct api_iw_param rts;
		struct api_iw_freq freq;
		struct sockaddr ap_addr;
		char pad[16];
	} u;
};

static void getIfaceIpv4AndMask(const char *ifname, char *ipOut, size_t ipSize,
	char *maskOut, size_t maskSize)
{
	int fd;
	struct ifreq ifr;

	if (ipOut != NULL && ipSize > 0) {
		ipOut[0] = '\0';
	}
	if (maskOut != NULL && maskSize > 0) {
		maskOut[0] = '\0';
	}
	if (ifname == NULL || ifname[0] == '\0') {
		return;
	}
	fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd < 0) {
		return;
	}
	fcntl(fd, F_SETFD, FD_CLOEXEC);
	if (ipOut != NULL && ipSize > 0) {
		memset(&ifr, 0, sizeof(ifr));
		strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
		if (ioctl(fd, SIOCGIFADDR, &ifr) == 0) {
			struct sockaddr_in *sin = (struct sockaddr_in *)&ifr.ifr_addr;
			snprintf(ipOut, ipSize, "%s", inet_ntoa(sin->sin_addr));
			ipOut[ipSize - 1] = '\0';
		}
	}
	if (maskOut != NULL && maskSize > 0) {
		memset(&ifr, 0, sizeof(ifr));
		strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
		if (ioctl(fd, SIOCGIFNETMASK, &ifr) == 0) {
			struct sockaddr_in *sin = (struct sockaddr_in *)&ifr.ifr_netmask;
			snprintf(maskOut, maskSize, "%s", inet_ntoa(sin->sin_addr));
			maskOut[maskSize - 1] = '\0';
		}
	}
	close(fd);
}

static void getIfaceMac(const char *ifname, char *macOut, size_t macSize)
{
	char pathBuf[64];
	FILE *fp;
	size_t len;

	if (macOut == NULL || macSize == 0) {
		return;
	}
	macOut[0] = '\0';
	if (ifname == NULL || ifname[0] == '\0') {
		return;
	}
	snprintf(pathBuf, sizeof(pathBuf), "/sys/class/net/%s/address", ifname);
	fp = fopen(pathBuf, "r");
	if (fp != NULL) {
		if (fgets(macOut, (int)macSize, fp) != NULL) {
			len = strlen(macOut);
			while (len > 0 && (macOut[len - 1] == '\n' || macOut[len - 1] == '\r' ||
			                   macOut[len - 1] == ' ' || macOut[len - 1] == '\t')) {
				macOut[--len] = '\0';
			}
		}
		fclose(fp);
	}
}

static void appendJsonLinesFile(api_dynbuf_t *db, const char *path)
{
	FILE *fp;
	char line[512];
	int first = 1;

	dynAppendRaw(db, "[", 1);
	fp = fopen(path, "r");
	if (fp != NULL) {
		while (fgets(line, sizeof(line), fp) != NULL && !db->oom) {
			char *p = line;
			size_t len;
			while (*p == ' ' || *p == '\t') {
				p++;
			}
			if (*p == '\0' || *p == '\n' || *p == '\r' || *p == '#') {
				continue;
			}
			len = strlen(p);
			while (len > 0 && (p[len - 1] == '\n' || p[len - 1] == '\r')) {
				p[--len] = '\0';
			}
			if (len == 0) {
				continue;
			}
			if (!first) {
				dynAppendRaw(db, ",", 1);
			}
			first = 0;
			dynAppendJsonStr(db, p);
		}
		fclose(fp);
	}
	dynAppendRaw(db, "]", 1);
}

static void appendActiveLeasesJson(api_dynbuf_t *db)
{
	FILE *fp;
	api_dhcp_lease_t lease;
	int first = 1;

	dynAppendRaw(db, "[", 1);
	fp = fopen("/tmp/udhcpd.leases", "rb");
	if (fp != NULL) {
		while (fread(&lease, sizeof(lease), 1, fp) == 1 && !db->oom) {
			char macStr[24];
			char ipStr[24];
			char expStr[48];
			struct in_addr ina;
			unsigned long expSec;

			snprintf(macStr, sizeof(macStr), "%02x:%02x:%02x:%02x:%02x:%02x",
				lease.chaddr[0], lease.chaddr[1], lease.chaddr[2],
				lease.chaddr[3], lease.chaddr[4], lease.chaddr[5]);
			ina.s_addr = (in_addr_t)lease.yiaddr;
			snprintf(ipStr, sizeof(ipStr), "%s", inet_ntoa(ina));
			ipStr[sizeof(ipStr) - 1] = '\0';
			expSec = (unsigned long)ntohl(lease.expires);
			if (expSec == 0UL) {
				snprintf(expStr, sizeof(expStr), "expired");
			} else {
				unsigned long d = expSec / 86400UL;
				unsigned long rem = expSec % 86400UL;
				unsigned long h = rem / 3600UL;
				unsigned long m = (rem % 3600UL) / 60UL;
				unsigned long s = rem % 60UL;
				if (d > 0UL) {
					snprintf(expStr, sizeof(expStr), "%lu days %02lu:%02lu:%02lu", d, h, m, s);
				} else {
					snprintf(expStr, sizeof(expStr), "%02lu:%02lu:%02lu", h, m, s);
				}
			}
			if (!first) {
				dynAppendRaw(db, ",", 1);
			}
			first = 0;
			dynAppendFmt(db, "{\"mac\":\"%s\",\"ip\":\"%s\",\"expires\":\"%s\"}",
				macStr, ipStr, expStr);
		}
		fclose(fp);
	}
	dynAppendRaw(db, "]", 1);
}

static void scanLiveProcAndTcp(int *hasUdhcpd, int *hasDropbear, int *hasTelnetd,
	int *hasUpnpd, int *hasDdns, int *hasWatchdog,
	int *hasSshjWatchdog, int *hasSshjClient,
	int *listenSsh, int *listenTelnet, int *estabRemoteSsh)
{
	DIR *dir;
	struct dirent *ent;
	FILE *fp;
	char line[256];

	*hasUdhcpd = 0;
	*hasDropbear = 0;
	*hasTelnetd = 0;
	*hasUpnpd = 0;
	*hasDdns = 0;
	*hasWatchdog = 0;
	*hasSshjWatchdog = 0;
	*hasSshjClient = 0;
	*listenSsh = 0;
	*listenTelnet = 0;
	*estabRemoteSsh = 0;

	dir = opendir("/proc");
	if (dir != NULL) {
		while ((ent = readdir(dir)) != NULL) {
			const char *dn = ent->d_name;
			char cmdPath[64];
			char cmdBuf[256];
			size_t i, n;
			int allDigits = 1;

			if (dn[0] == '\0') {
				continue;
			}
			for (i = 0; dn[i] != '\0'; i++) {
				if (!isdigit((unsigned char)dn[i])) {
					allDigits = 0;
					break;
				}
			}
			if (!allDigits) {
				continue;
			}
			snprintf(cmdPath, sizeof(cmdPath), "/proc/%s/cmdline", dn);
			fp = fopen(cmdPath, "rb");
			if (fp != NULL) {
				n = fread(cmdBuf, 1, sizeof(cmdBuf) - 1, fp);
				fclose(fp);
				if (n > 0) {
					for (i = 0; i < n; i++) {
						if (cmdBuf[i] == '\0') {
							cmdBuf[i] = ' ';
						}
					}
					cmdBuf[n] = '\0';
					if (strstr(cmdBuf, "udhcpd") != NULL) *hasUdhcpd = 1;
					if (strstr(cmdBuf, "dropbear") != NULL) *hasDropbear = 1;
					if (strstr(cmdBuf, "telnetd") != NULL) *hasTelnetd = 1;
					if (strstr(cmdBuf, "upnpd") != NULL) *hasUpnpd = 1;
					if (strstr(cmdBuf, "ddns_updater.sh") != NULL) *hasDdns = 1;
					if (strstr(cmdBuf, "net_watchdog.sh") != NULL) *hasWatchdog = 1;
					if (strstr(cmdBuf, "sshj_tunnel.sh") != NULL) *hasSshjWatchdog = 1;
					if ((strstr(cmdBuf, "ssh") != NULL || strstr(cmdBuf, "dbclient") != NULL) &&
					    strstr(cmdBuf, "ssh-j.com") != NULL) {
						*hasSshjClient = 1;
					}
				}
			}
		}
		closedir(dir);
	}

	fp = fopen("/proc/net/tcp", "r");
	if (fp != NULL) {
		if (fgets(line, sizeof(line), fp) != NULL) {
			while (fgets(line, sizeof(line), fp) != NULL) {
				unsigned int locPort = 0, remPort = 0, st = 0;
				if (sscanf(line, "%*d: %*x:%x %*x:%x %x", &locPort, &remPort, &st) == 3) {
					if (st == 0x0AU && locPort == 0x0016U) {
						*listenSsh = 1;
					} else if (st == 0x0AU && locPort == 0x0017U) {
						*listenTelnet = 1;
					} else if (st == 0x01U && remPort == 0x0016U) {
						*estabRemoteSsh = 1;
					}
				}
			}
		}
		fclose(fp);
	}
}

static void readLiveWlanRts(char *out, size_t outSize)
{
	int fd;
	struct api_iwreq wrq;

	if (out == NULL || outSize == 0) {
		return;
	}
	out[0] = '\0';
	fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd >= 0) {
		fcntl(fd, F_SETFD, FD_CLOEXEC);
		memset(&wrq, 0, sizeof(wrq));
		strncpy(wrq.if_name, "wlan0", IFNAMSIZ - 1);
		if (ioctl(fd, API_SIOCGIWRTS, &wrq) == 0 && !wrq.u.rts.disabled && wrq.u.rts.value > 0) {
			snprintf(out, outSize, "%d", wrq.u.rts.value);
			out[outSize - 1] = '\0';
		}
		close(fd);
	}
	if (out[0] == '\0') {
		websGetParamOrDef("RTSThreshold", "1600", out, outSize);
	}
}

static void readLiveDefaultGw(char *out, size_t outSize)
{
	FILE *fp;
	char line[256];

	if (out == NULL || outSize == 0) {
		return;
	}
	out[0] = '\0';
	fp = fopen("/proc/net/route", "r");
	if (fp == NULL) {
		return;
	}
	if (fgets(line, sizeof(line), fp) != NULL) {
		while (fgets(line, sizeof(line), fp) != NULL) {
			char ifn[32];
			unsigned long dstHex = 1, gwHex = 0;
			unsigned int flags = 0;
			if (sscanf(line, "%31s %lx %lx %x", ifn, &dstHex, &gwHex, &flags) == 4) {
				if (dstHex == 0 && (flags & 1) && gwHex != 0) {
					struct in_addr ina;
					ina.s_addr = (in_addr_t)gwHex;
					snprintf(out, outSize, "%s", inet_ntoa(ina));
					out[outSize - 1] = '\0';
					break;
				}
			}
		}
	}
	fclose(fp);
}

static void readLiveResolvDns(char *d1, size_t d1Sz, char *d2, size_t d2Sz)
{
	FILE *fp;
	char line[128];

	if (d1 != NULL && d1Sz > 0) d1[0] = '\0';
	if (d2 != NULL && d2Sz > 0) d2[0] = '\0';
	fp = fopen("/tmp/resolv.conf", "r");
	if (fp == NULL) {
		fp = fopen("/etc/resolv.conf", "r");
	}
	if (fp == NULL) {
		return;
	}
	while (fgets(line, sizeof(line), fp) != NULL) {
		char ip[32];
		if (sscanf(line, " nameserver %31s", ip) == 1) {
			if (d1 != NULL && d1[0] == '\0') {
				snprintf(d1, d1Sz, "%s", ip);
				d1[d1Sz - 1] = '\0';
			} else if (d2 != NULL && d2[0] == '\0' && (d1 == NULL || strcmp(d1, ip) != 0)) {
				snprintf(d2, d2Sz, "%s", ip);
				d2[d2Sz - 1] = '\0';
				break;
			}
		}
	}
	fclose(fp);
}

void websReadLiveWlanIoctl(char *essidOut, size_t essidSz,
	char *chOut, size_t chSz, char *bandOut, size_t bandSz,
	char *bssidOut, size_t bssidSz)
{
	int fd;
	struct api_iwreq wrq;
	char essidBuf[36];

	if (essidOut != NULL && essidSz > 0) essidOut[0] = '\0';
	if (chOut != NULL && chSz > 0) chOut[0] = '\0';
	if (bandOut != NULL && bandSz > 0) bandOut[0] = '\0';
	if (bssidOut != NULL && bssidSz > 0) bssidOut[0] = '\0';

	fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd < 0) {
		return;
	}
	fcntl(fd, F_SETFD, FD_CLOEXEC);

	if (essidOut != NULL && essidSz > 0) {
		memset(&wrq, 0, sizeof(wrq));
		memset(essidBuf, 0, sizeof(essidBuf));
		strncpy(wrq.if_name, "wlan0", IFNAMSIZ - 1);
		wrq.u.essid.pointer = essidBuf;
		wrq.u.essid.length = (unsigned short)(sizeof(essidBuf) - 1);
		if (ioctl(fd, API_SIOCGIWESSID, &wrq) == 0 && essidBuf[0] != '\0') {
			size_t len = (wrq.u.essid.length < sizeof(essidBuf)) ? wrq.u.essid.length : (sizeof(essidBuf) - 1);
			essidBuf[len] = '\0';
			snprintf(essidOut, essidSz, "%s", essidBuf);
			essidOut[essidSz - 1] = '\0';
		}
	}

	if ((chOut != NULL && chSz > 0) || (bandOut != NULL && bandSz > 0)) {
		memset(&wrq, 0, sizeof(wrq));
		strncpy(wrq.if_name, "wlan0", IFNAMSIZ - 1);
		if (ioctl(fd, API_SIOCGIWFREQ, &wrq) == 0 && wrq.u.freq.m > 0) {
			long val = (long)wrq.u.freq.m;
			int exp = (int)wrq.u.freq.e;
			int ch = 0;
			int band = -1;

			if (exp == 0 && val >= 1 && val <= 200) {
				ch = (int)val;
				band = (ch > 14) ? 0 : 1;
			} else {
				while (exp > 6 && val < 10000000L) { val *= 10L; exp--; }
				while (exp < 6 && val > 0L) { val /= 10L; exp++; }
				if (val >= 2412L && val <= 2484L) {
					ch = (val == 2484L) ? 14 : (int)((val - 2407L) / 5L);
					band = 1;
				} else if (val >= 5000L && val <= 5900L) {
					ch = (int)((val - 5000L) / 5L);
					band = 0;
				}
			}
			if (ch > 0 && chOut != NULL && chSz > 0) {
				snprintf(chOut, chSz, "%d", ch);
				chOut[chSz - 1] = '\0';
			}
			if (band >= 0 && bandOut != NULL && bandSz > 0) {
				snprintf(bandOut, bandSz, "%d", band);
				bandOut[bandSz - 1] = '\0';
			}
		}
	}

	if (bssidOut != NULL && bssidSz > 0) {
		memset(&wrq, 0, sizeof(wrq));
		strncpy(wrq.if_name, "wlan0", IFNAMSIZ - 1);
		if (ioctl(fd, API_SIOCGIWAP, &wrq) == 0) {
			const unsigned char *m = (const unsigned char *)wrq.u.ap_addr.sa_data;
			if ((m[0] | m[1] | m[2] | m[3] | m[4] | m[5]) != 0) {
				snprintf(bssidOut, bssidSz, "%02X:%02X:%02X:%02X:%02X:%02X",
					m[0], m[1], m[2], m[3], m[4], m[5]);
				bssidOut[bssidSz - 1] = '\0';
			}
		}
	}

	close(fd);
}

static void readFwDate(char *out, size_t outSize)
{
	FILE *fp;
	char line[256];
	char *p;
	size_t len;

	if (out == NULL || outSize == 0) {
		return;
	}
	out[0] = '\0';
	fp = fopen("/root/mtlk/web/fw_version.txt", "r");
	if (fp != NULL) {
		while (fgets(line, sizeof(line), fp) != NULL) {
			if (strncmp(line, "ProjectFirmwareVersionDate=", 27) == 0) {
				p = line + 27;
				while (*p == ' ' || *p == '\t' || *p == '"') {
					p++;
				}
				snprintf(out, outSize, "%s", p);
				len = strlen(out);
				while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r' ||
				                   out[len - 1] == '"' || out[len - 1] == ' ')) {
					out[--len] = '\0';
				}
				break;
			}
		}
		fclose(fp);
	}
}

/************************** Per-Endpoint API Handlers *************************/

static char gApiBody[8192];

static void handleApiStatus(webs_t wp)
{
	char *body = gApiBody;
	FILE *fp;
	char line[256];
	unsigned long uptimeSec = 0;
	unsigned long memTotal = 0, memFree = 0, buffers = 0, cached = 0;
	unsigned long commitLimit = 0, committedAs = 0;
	int tcpEstab = 0, tcpListen = 0, tcpCloseWait = 0;
	int busy;
	char hostRaw[64], hostEsc[128], netType[16], netTypeEsc[32], verRaw[96], verEsc[192];
	char loadStr[64], loadEsc[96];
	char ipRaw[32], maskRaw[32], macRaw[32], gwRaw[32], d1Raw[32], d2Raw[32];
	char ipEsc[48], maskEsc[48], macEsc[48], gwEsc[48], d1Esc[48], d2Esc[48];

	memset(hostRaw, 0, sizeof(hostRaw));
	memset(netType, 0, sizeof(netType));
	memset(verRaw, 0, sizeof(verRaw));
	memset(loadStr, 0, sizeof(loadStr));
	memset(ipRaw, 0, sizeof(ipRaw));
	memset(maskRaw, 0, sizeof(maskRaw));
	memset(macRaw, 0, sizeof(macRaw));
	memset(gwRaw, 0, sizeof(gwRaw));
	memset(d1Raw, 0, sizeof(d1Raw));
	memset(d2Raw, 0, sizeof(d2Raw));
	if (gethostname(hostRaw, sizeof(hostRaw) - 1) != 0 ||
	    hostRaw[0] == '\0' || strcmp(hostRaw, "(none)") == 0) {
		MT_Get_Param("HostName", hostRaw, sizeof(hostRaw) - 1);
		hostRaw[sizeof(hostRaw) - 1] = '\0';
	}
	MT_Get_Param("network_type", netType, sizeof(netType) - 1);
	netType[sizeof(netType) - 1] = '\0';
	readLiveDefaultGw(gwRaw, sizeof(gwRaw));
	if (gwRaw[0] == '\0') {
		MT_Get_Param("default_gw", gwRaw, sizeof(gwRaw) - 1);
		gwRaw[sizeof(gwRaw) - 1] = '\0';
	}
	readLiveResolvDns(d1Raw, sizeof(d1Raw), d2Raw, sizeof(d2Raw));
	if (d1Raw[0] == '\0') {
		MT_Get_Param("DHCPDDNS1", d1Raw, sizeof(d1Raw) - 1);
		d1Raw[sizeof(d1Raw) - 1] = '\0';
	}
	if (d2Raw[0] == '\0') {
		MT_Get_Param("DHCPDDNS2", d2Raw, sizeof(d2Raw) - 1);
		d2Raw[sizeof(d2Raw) - 1] = '\0';
	}
	jsonEscapeCopy(hostEsc, sizeof(hostEsc), hostRaw);
	jsonEscapeCopy(netTypeEsc, sizeof(netTypeEsc), netType);
	jsonEscapeCopy(gwEsc, sizeof(gwEsc), gwRaw);
	jsonEscapeCopy(d1Esc, sizeof(d1Esc), d1Raw);
	jsonEscapeCopy(d2Esc, sizeof(d2Esc), d2Raw);

	getIfaceIpv4AndMask("br0", ipRaw, sizeof(ipRaw), maskRaw, sizeof(maskRaw));
	if (ipRaw[0] == '\0') {
		MT_Get_Param("ip_lan", ipRaw, sizeof(ipRaw) - 1);
		ipRaw[sizeof(ipRaw) - 1] = '\0';
	}
	if (maskRaw[0] == '\0') {
		MT_Get_Param("subnet_lan", maskRaw, sizeof(maskRaw) - 1);
		maskRaw[sizeof(maskRaw) - 1] = '\0';
	}
	getIfaceMac("br0", macRaw, sizeof(macRaw));
	if (macRaw[0] == '\0') {
		MT_Get_Param("mac_lan", macRaw, sizeof(macRaw) - 1);
		macRaw[sizeof(macRaw) - 1] = '\0';
	}
	jsonEscapeCopy(ipEsc, sizeof(ipEsc), ipRaw);
	jsonEscapeCopy(maskEsc, sizeof(maskEsc), maskRaw);
	jsonEscapeCopy(macEsc, sizeof(macEsc), macRaw);

	busy = (isWaitOtherProcessBusy() != 0 || access("/var/old_web_pid", F_OK) == 0) ? 1 : 0;

	fp = fopen("/proc/uptime", "r");
	if (fp != NULL) {
		if (fgets(line, sizeof(line), fp) != NULL) {
			sscanf(line, "%lu", &uptimeSec);
		}
		fclose(fp);
	}

	fp = fopen("/proc/loadavg", "r");
	if (fp != NULL) {
		if (fgets(line, sizeof(line), fp) != NULL) {
			char l1[16], l5[16], l15[16];
			if (sscanf(line, "%15s %15s %15s", l1, l5, l15) == 3) {
				snprintf(loadStr, sizeof(loadStr), "%s %s %s", l1, l5, l15);
			}
		}
		fclose(fp);
	}
	jsonEscapeCopy(loadEsc, sizeof(loadEsc), loadStr);

	fp = fopen("/proc/meminfo", "r");
	if (fp != NULL) {
		while (fgets(line, sizeof(line), fp) != NULL) {
			unsigned long val = 0;
			if (sscanf(line, "MemTotal: %lu", &val) == 1) memTotal = val;
			else if (sscanf(line, "MemFree: %lu", &val) == 1) memFree = val;
			else if (sscanf(line, "Buffers: %lu", &val) == 1) buffers = val;
			else if (sscanf(line, "Cached: %lu", &val) == 1) cached = val;
			else if (sscanf(line, "CommitLimit: %lu", &val) == 1) commitLimit = val;
			else if (sscanf(line, "Committed_AS: %lu", &val) == 1) committedAs = val;
		}
		fclose(fp);
	}

	fp = fopen("/proc/net/tcp", "r");
	if (fp != NULL) {
		if (fgets(line, sizeof(line), fp) != NULL) {
			while (fgets(line, sizeof(line), fp) != NULL) {
				unsigned int st = 0;
				if (sscanf(line, "%*d: %*x:%*x %*x:%*x %x", &st) == 1) {
					if (st == 1) tcpEstab++;
					else if (st == 10) tcpListen++;
					else if (st == 8) tcpCloseWait++;
				}
			}
		}
		fclose(fp);
	}

	fp = fopen("/etc/version", "r");
	if (fp != NULL) {
		if (fgets(verRaw, sizeof(verRaw), fp) != NULL) {
			size_t len = strlen(verRaw);
			while (len > 0 && (verRaw[len - 1] == '\n' || verRaw[len - 1] == '\r')) {
				verRaw[--len] = '\0';
			}
		}
		fclose(fp);
	}
	jsonEscapeCopy(verEsc, sizeof(verEsc), verRaw);

	snprintf(body, sizeof(gApiBody),
		"{\"model\":\"WAP610N\",\"hostname\":\"%s\",\"network_type\":\"%s\","
		"\"version\":\"%s\",\"uptime_sec\":%lu,\"busy\":%d,\"load\":\"%s\","
		"\"ip\":\"%s\",\"mask\":\"%s\",\"mac\":\"%s\",\"gateway\":\"%s\","
		"\"dns1\":\"%s\",\"dns2\":\"%s\","
		"\"mem_kb\":{\"total\":%lu,\"free\":%lu,\"buffers\":%lu,\"cached\":%lu,"
		"\"commit_limit\":%lu,\"committed_as\":%lu},"
		"\"tcp\":{\"established\":%d,\"listen\":%d,\"close_wait\":%d}}\n",
		hostEsc, netTypeEsc, verEsc, uptimeSec, busy, loadEsc,
		ipEsc, maskEsc, macEsc, gwEsc, d1Esc, d2Esc,
		memTotal, memFree, buffers, cached, commitLimit, committedAs,
		tcpEstab, tcpListen, tcpCloseWait);
	body[sizeof(gApiBody) - 1] = '\0';
	sendJsonResponse(wp, 200, body);
}

static void handleApiConfig(webs_t wp)
{
	static const char * const paramMap[][2] = {
		{"network_type", "network_type"},
		{"ip_config_method", "ip_config_method"},
		{"hostname", "HostName"},
		{"ip_lan", "ip_lan"},
		{"subnet_lan", "subnet_lan"},
		{"default_gw", "default_gw"},
		{"dns1", "DHCPDDNS1"},
		{"dns2", "DHCPDDNS2"},
		{"mac_lan", "mac_lan"},
		{"language", "Language"},
		{"frequency_band", "FrequencyBand"},
		{"country", "Country"},
		{"channel_bonding", "ChannelBonding"},
		{"upper_lower", "UpperLowerChannelBonding"},
		{"essid", "NonProc_ESSID"},
		{"security_mode", "NonProcSecurityMode"},
		{"wep_key_len", "NonProc_WepKeyLength"},
		{"wep_tx_idx", "WepTxKeyIdx"},
		{"wep_auth", "NonProc_Authentication"},
		{"wep_key0", "WepKeys_DefaultKey0"},
		{"wep_key1", "WepKeys_DefaultKey1"},
		{"wep_key2", "WepKeys_DefaultKey2"},
		{"wep_key3", "WepKeys_DefaultKey3"},
		{"wpa_pers_mode", "NonProc_WPA_Personal_Mode"},
		{"wpa_pers_enc", "NonProc_WPA_Personal_Encapsulation"},
		{"wpa_psk", "NonProc_WPA_Personal_PSK"},
		{"wpa_ent_mode", "NonProc_WPA_Enterprise_Mode"},
		{"wpa_ent_enc", "NonProc_WPA_Enterprise_Encapsulation"},
		{"wpa_rad_ip", "NonProc_WPA_Enterprise_Radius_IP"},
		{"wpa_rad_port", "NonProc_WPA_Enterprise_Radius_Port"},
		{"wpa_rad_key", "NonProc_WPA_Enterprise_Radius_Key"},
		{"wpa_rad_rekey", "NonProc_WPA_Enterprise_Radius_ReKey_Interval"},
		{"wps_active", "NonProc_WPS_ActivateWPS"},
		{"wps_pin", "NonProc_WPS_DevicePIN"},
		{"radar_detect", "11hRadarDetect"},
		{"aocs_restrict_ch", "AocsRestrictCh"},
		{"ldpc", "AdvancedCoding"},
		{"hidden_ssid", "HiddenSSID"},
		{"erp_prot", "ERPProtectionType"},
		{"obss_prot", "OverlappingBSSProtection"},
		{"n_prot", "11nProtectionType"},
		{"ap_forwarding", "APforwarding"},
		{"reliable_mcast", "ReliableMulticast"},
		{"tx_power", "PowerSelection"},
		{"use_11q_map", "Use11QMap"},
		{"eth_down_up", "EthDownUp"},
		{"auth_timeout", "AuthenticationTimeout"},
		{"wireless_mgmt", "WirelessMgmtEnabled"}
	};
	char *body = gApiBody;
	size_t pos = 0;
	size_t idx;
	size_t total = sizeof(paramMap) / sizeof(paramMap[0]);
	char esc[256];
	char cfgChRaw[24], cfgChEsc[48];
	char chRaw[24], chEsc[48];
	char bssidRaw[32], bssidEsc[64];
	char fwDateRaw[96], fwDateEsc[192];
	char liveEssid[64], liveBand[16], liveCountry[16], liveCountryEsc[32], liveHost[64];
	char liveD1[32], liveD2[32], liveGw[32], liveIp[32], liveMask[32];

	memset(cfgChRaw, 0, sizeof(cfgChRaw));
	memset(chRaw, 0, sizeof(chRaw));
	memset(bssidRaw, 0, sizeof(bssidRaw));
	memset(fwDateRaw, 0, sizeof(fwDateRaw));
	memset(liveEssid, 0, sizeof(liveEssid));
	memset(liveBand, 0, sizeof(liveBand));
	memset(liveCountry, 0, sizeof(liveCountry));
	memset(liveHost, 0, sizeof(liveHost));
	memset(liveD1, 0, sizeof(liveD1));
	memset(liveD2, 0, sizeof(liveD2));
	memset(liveGw, 0, sizeof(liveGw));
	memset(liveIp, 0, sizeof(liveIp));
	memset(liveMask, 0, sizeof(liveMask));
	websReadLiveWlanIoctl(liveEssid, sizeof(liveEssid), chRaw, sizeof(chRaw),
		liveBand, sizeof(liveBand), bssidRaw, sizeof(bssidRaw));
	websReadProcFirstLine("/proc/sys/dev/mtlk/wlan0/Country", liveCountry, sizeof(liveCountry));
	if (gethostname(liveHost, sizeof(liveHost) - 1) != 0 || strcmp(liveHost, "(none)") == 0) {
		liveHost[0] = '\0';
	}
	getIfaceIpv4AndMask("br0", liveIp, sizeof(liveIp), liveMask, sizeof(liveMask));
	readLiveDefaultGw(liveGw, sizeof(liveGw));
	readLiveResolvDns(liveD1, sizeof(liveD1), liveD2, sizeof(liveD2));

	pos = jsonAppend(body, sizeof(gApiBody), pos, "{");
	for (idx = 0; idx < total; idx++) {
		char procBuf[128];
		char procPath[128];
		const char *k = paramMap[idx][0];
		const char *p = paramMap[idx][1];
		getParamEsc(p, esc, sizeof(esc));
		if (strcmp(k, "country") == 0 && liveCountry[0] != '\0') {
			jsonEscapeCopy(esc, sizeof(esc), liveCountry);
		} else if (strcmp(k, "essid") == 0 && liveEssid[0] != '\0') {
			jsonEscapeCopy(esc, sizeof(esc), liveEssid);
		} else if (strcmp(k, "frequency_band") == 0 && liveBand[0] != '\0') {
			jsonEscapeCopy(esc, sizeof(esc), liveBand);
		} else if (strcmp(k, "hostname") == 0 && liveHost[0] != '\0') {
			jsonEscapeCopy(esc, sizeof(esc), liveHost);
		} else if (strcmp(k, "ip_lan") == 0 && liveIp[0] != '\0') {
			jsonEscapeCopy(esc, sizeof(esc), liveIp);
		} else if (strcmp(k, "subnet_lan") == 0 && liveMask[0] != '\0') {
			jsonEscapeCopy(esc, sizeof(esc), liveMask);
		} else if (strcmp(k, "default_gw") == 0 && liveGw[0] != '\0') {
			jsonEscapeCopy(esc, sizeof(esc), liveGw);
		} else if (strcmp(k, "dns1") == 0 && esc[0] == '\0' && liveD1[0] != '\0') {
			jsonEscapeCopy(esc, sizeof(esc), liveD1);
		} else if (strcmp(k, "dns2") == 0 && esc[0] == '\0' && liveD2[0] != '\0') {
			jsonEscapeCopy(esc, sizeof(esc), liveD2);
		} else if (strcmp(k, "channel_bonding") == 0 || strcmp(k, "upper_lower") == 0 ||
		           strcmp(k, "hidden_ssid") == 0 || strcmp(k, "ap_forwarding") == 0 ||
		           strcmp(k, "tx_power") == 0 || strcmp(k, "ldpc") == 0 ||
		           strcmp(k, "erp_prot") == 0 || strcmp(k, "n_prot") == 0 ||
		           strcmp(k, "obss_prot") == 0 || strcmp(k, "reliable_mcast") == 0 ||
		           strcmp(k, "radar_detect") == 0 || strcmp(k, "use_11q_map") == 0) {
			snprintf(procPath, sizeof(procPath), "/proc/sys/dev/mtlk/wlan0/%s", p);
			if (websReadProcFirstLine(procPath, procBuf, sizeof(procBuf))) {
				jsonEscapeCopy(esc, sizeof(esc), procBuf);
			}
		}
		pos = jsonAppend(body, sizeof(gApiBody), pos, "%s\"%s\":\"%s\"",
			(idx == 0) ? "" : ",", k, esc);
	}
	MT_Get_Param("Channel", cfgChRaw, sizeof(cfgChRaw) - 1);
	cfgChRaw[sizeof(cfgChRaw) - 1] = '\0';
	if (chRaw[0] == '\0') {
		snprintf(chRaw, sizeof(chRaw), "%s", cfgChRaw);
		chRaw[sizeof(chRaw) - 1] = '\0';
	}
	if (bssidRaw[0] == '\0') {
		getIfaceMac("wlan0", bssidRaw, sizeof(bssidRaw));
		if (bssidRaw[0] == '\0') {
			MT_Get_Param("BSSID", bssidRaw, sizeof(bssidRaw) - 1);
			bssidRaw[sizeof(bssidRaw) - 1] = '\0';
		}
	}
	if (liveCountry[0] == '\0') {
		MT_Get_Param("Country", liveCountry, sizeof(liveCountry) - 1);
		liveCountry[sizeof(liveCountry) - 1] = '\0';
	}
	jsonEscapeCopy(cfgChEsc, sizeof(cfgChEsc), cfgChRaw);
	jsonEscapeCopy(chEsc, sizeof(chEsc), chRaw);
	jsonEscapeCopy(bssidEsc, sizeof(bssidEsc), bssidRaw);
	jsonEscapeCopy(liveCountryEsc, sizeof(liveCountryEsc), liveCountry);
	readFwDate(fwDateRaw, sizeof(fwDateRaw));
	jsonEscapeCopy(fwDateEsc, sizeof(fwDateEsc), fwDateRaw);
	pos = jsonAppend(body, sizeof(gApiBody), pos,
		",\"channel\":\"%s\",\"live_channel\":\"%s\",\"live_country\":\"%s\",\"bssid\":\"%s\",\"fw_date\":\"%s\"}\n",
		cfgChEsc, chEsc, liveCountryEsc, bssidEsc, fwDateEsc);
	body[sizeof(gApiBody) - 1] = '\0';
	if (pos >= sizeof(gApiBody) - 1) {
		sendJsonResponse(wp, 500, "{\"error\":\"config_json_truncated\"}\n");
		return;
	}
	sendJsonResponse(wp, 200, body);
}

static void handleApiWmm(webs_t wp)
{
	static const char * const acNames[4] = {"AC_BK", "AC_BE", "AC_VI", "AC_VO"};
	static const char * const acFields[16] = {
		"UseAggregation", "AcceptAggregation", "MaxNumOfPackets", "MaxNumOfBytes",
		"TimeoutInterval", "MinSizeOfPacketInAggr", "ADDBATimeout", "AggregationWindowSize",
		"CWmin", "CWmax", "AIFSN", "TXOP",
		"CWmin_AP", "CWmax_AP", "AIFSN_AP", "TXOP_AP"
	};
	char *body = gApiBody;
	char curWmmEsc[32], esc[64], pname[64];
	size_t pos = 0;
	size_t i, j;

	getParamEsc("CurrentWMM", curWmmEsc, sizeof(curWmmEsc));
	pos = jsonAppend(body, sizeof(gApiBody), pos, "{\"current_wmm\":\"%s\",\"ac\":{", curWmmEsc);
	for (i = 0; i < 4; i++) {
		pos = jsonAppend(body, sizeof(gApiBody), pos, "%s\"%s\":{",
			(i == 0) ? "" : ",", acNames[i]);
		for (j = 0; j < 16; j++) {
			snprintf(pname, sizeof(pname), "%s_%s", acNames[i], acFields[j]);
			getParamEsc(pname, esc, sizeof(esc));
			pos = jsonAppend(body, sizeof(gApiBody), pos, "%s\"%s\":\"%s\"",
				(j == 0) ? "" : ",", acFields[j], esc);
		}
		pos = jsonAppend(body, sizeof(gApiBody), pos, "}");
	}
	pos = jsonAppend(body, sizeof(gApiBody), pos, "}}\n");
	body[sizeof(gApiBody) - 1] = '\0';
	if (pos >= sizeof(gApiBody) - 1) {
		sendJsonResponse(wp, 500, "{\"error\":\"wmm_json_truncated\"}\n");
		return;
	}
	sendJsonResponse(wp, 200, body);
}

static void handleApiClients(webs_t wp)
{
	char *body = gApiBody;
	FILE *fp;
	char line[256];
	api_arp_entry_t arpList[64];
	int arpCount = 0;
	api_dhcp_lease_t lease;
	struct {
		char mac[20];
		char ip[20];
		char name[64];
	} stLeases[32];
	int stCount = 0;
	api_br_fdb_t recs[32];
	size_t nread, i;
	size_t pos = 0;
	int count = 0;
	int wlsPort = -1;

	fp = fopen("/proc/net/arp", "r");
	if (fp != NULL) {
		if (fgets(line, sizeof(line), fp) != NULL) {
			while (arpCount < 64 && fgets(line, sizeof(line), fp) != NULL) {
				char ipBuf[20], macBuf[20];
				unsigned int flags = 0;
				if (sscanf(line, "%19s 0x%*x 0x%x %19s", ipBuf, &flags, macBuf) == 3) {
					if (flags != 0 && strcmp(macBuf, "00:00:00:00:00:00") != 0) {
						snprintf(arpList[arpCount].ip, sizeof(arpList[arpCount].ip), "%s", ipBuf);
						snprintf(arpList[arpCount].mac, sizeof(arpList[arpCount].mac), "%s", macBuf);
						arpCount++;
					}
				}
			}
		}
		fclose(fp);
	}

	fp = fopen("/tmp/udhcpd.leases", "rb");
	if (fp != NULL) {
		while (arpCount < 64 && fread(&lease, sizeof(lease), 1, fp) == 1) {
			char macBuf[20];
			struct in_addr ina;
			int a, found = 0;
			snprintf(macBuf, sizeof(macBuf), "%02x:%02x:%02x:%02x:%02x:%02x",
				lease.chaddr[0], lease.chaddr[1], lease.chaddr[2],
				lease.chaddr[3], lease.chaddr[4], lease.chaddr[5]);
			for (a = 0; a < arpCount; a++) {
				if (strcasecmp(arpList[a].mac, macBuf) == 0) {
					found = 1;
					break;
				}
			}
			if (!found && lease.yiaddr != 0) {
				ina.s_addr = (in_addr_t)lease.yiaddr;
				snprintf(arpList[arpCount].ip, sizeof(arpList[arpCount].ip), "%s", inet_ntoa(ina));
				snprintf(arpList[arpCount].mac, sizeof(arpList[arpCount].mac), "%s", macBuf);
				arpCount++;
			}
		}
		fclose(fp);
	}

	fp = fopen("/mnt/jffs2/dhcp_static.conf", "r");
	if (fp != NULL) {
		while (stCount < 32 && fgets(line, sizeof(line), fp) != NULL) {
			char *p1, *p2, *p3;
			size_t len = strlen(line);
			while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
				line[--len] = '\0';
			}
			if (line[0] == '\0' || line[0] == '#') {
				continue;
			}
			p1 = line;
			p2 = strchr(p1, '|');
			if (p2 == NULL) continue;
			*p2++ = '\0';
			p3 = strchr(p2, '|');
			if (p3 != NULL) {
				*p3++ = '\0';
			} else {
				p3 = "";
			}
			snprintf(stLeases[stCount].mac, sizeof(stLeases[stCount].mac), "%s", p1);
			snprintf(stLeases[stCount].ip, sizeof(stLeases[stCount].ip), "%s", p2);
			snprintf(stLeases[stCount].name, sizeof(stLeases[stCount].name), "%s", p3);
			stCount++;
		}
		fclose(fp);
	}

	pos = jsonAppend(body, sizeof(gApiBody), pos, "{\"clients\":[");
	fp = fopen("/sys/class/net/br0/brforward", "rb");
	if (fp != NULL) {
		wlsPort = getWLSBridgePort();
		while ((nread = fread(recs, sizeof(api_br_fdb_t), 32, fp)) > 0) {
			for (i = 0; i < nread; i++) {
				char macStr[20], ipEsc[48], nameEsc[128];
				const char *ipStr = "";
				const char *nameRaw = "";
				const char *ifaceStr;
				int a;
				if (recs[i].is_local) {
					continue;
				}
				if (pos + 256 >= sizeof(gApiBody)) {
					break;
				}
				snprintf(macStr, sizeof(macStr), "%02x:%02x:%02x:%02x:%02x:%02x",
					recs[i].mac_addr[0], recs[i].mac_addr[1], recs[i].mac_addr[2],
					recs[i].mac_addr[3], recs[i].mac_addr[4], recs[i].mac_addr[5]);
				for (a = 0; a < arpCount; a++) {
					if (strcasecmp(arpList[a].mac, macStr) == 0) {
						ipStr = arpList[a].ip;
						break;
					}
				}
				for (a = 0; a < stCount; a++) {
					if (strcasecmp(stLeases[a].mac, macStr) == 0) {
						if (ipStr[0] == '\0') ipStr = stLeases[a].ip;
						nameRaw = stLeases[a].name;
						break;
					}
				}
				jsonEscapeCopy(ipEsc, sizeof(ipEsc), ipStr);
				jsonEscapeCopy(nameEsc, sizeof(nameEsc), nameRaw);
				ifaceStr = (wlsPort > 0 && (int)recs[i].port_no == wlsPort) ? "Wi-Fi" : "LAN";
				pos = jsonAppend(body, sizeof(gApiBody), pos,
					"%s{\"mac\":\"%s\",\"ip\":\"%s\",\"name\":\"%s\",\"iface\":\"%s\"}",
					(count == 0) ? "" : ",", macStr, ipEsc, nameEsc, ifaceStr);
				count++;
			}
			if (pos + 256 >= sizeof(gApiBody)) {
				break;
			}
		}
		fclose(fp);
	}
	pos = jsonAppend(body, sizeof(gApiBody), pos, "]}\n");
	body[sizeof(gApiBody) - 1] = '\0';
	sendJsonResponse(wp, 200, body);
}

static void handleApiWifi(webs_t wp)
{
	char *body = gApiBody;
	FILE *fp;
	char line[256];
	char essidRaw[64], essidEsc[128];
	char channel[16], channelEsc[32];
	char netMode[16], netModeEsc[32];
	char bonding[16], bondingEsc[32];
	char auth[32], authEsc[64];
	char secMode[16], secModeEsc[32];
	char rfBand[16], rfBandEsc[32];
	char wpsMode[16], wpsModeEsc[32];
	unsigned long wlanRxB = 0, wlanRxP = 0, wlanTxB = 0, wlanTxP = 0;
	unsigned long ethRxB = 0, ethRxP = 0, ethTxB = 0, ethTxP = 0;

	memset(essidRaw, 0, sizeof(essidRaw));
	memset(channel, 0, sizeof(channel));
	memset(netMode, 0, sizeof(netMode));
	memset(bonding, 0, sizeof(bonding));
	memset(auth, 0, sizeof(auth));
	memset(secMode, 0, sizeof(secMode));
	memset(rfBand, 0, sizeof(rfBand));
	memset(wpsMode, 0, sizeof(wpsMode));

	MT_Get_Param("NonProc_ESSID", essidRaw, sizeof(essidRaw) - 1);
	if (essidRaw[0] == '\0') {
		MT_Get_Param("ESSID", essidRaw, sizeof(essidRaw) - 1);
	}
	MT_Get_Param("Channel", channel, sizeof(channel) - 1);
	MT_Get_Param("NetworkMode", netMode, sizeof(netMode) - 1);
	MT_Get_Param("ChannelBonding", bonding, sizeof(bonding) - 1);
	MT_Get_Param("Authentication", auth, sizeof(auth) - 1);
	MT_Get_Param("NonProcSecurityMode", secMode, sizeof(secMode) - 1);
	MT_Get_Param("FrequencyBand", rfBand, sizeof(rfBand) - 1);
	if (rfBand[0] == '\0') {
		MT_Get_Param("RF_Band", rfBand, sizeof(rfBand) - 1);
	}
	{
		char liveEssid[64], liveCh[24], liveBand[16], liveBond[16];
		websReadLiveWlanIoctl(liveEssid, sizeof(liveEssid), liveCh, sizeof(liveCh),
			liveBand, sizeof(liveBand), NULL, 0);
		if (liveEssid[0] != '\0') {
			snprintf(essidRaw, sizeof(essidRaw), "%s", liveEssid);
		}
		if (liveCh[0] != '\0') {
			snprintf(channel, sizeof(channel), "%s", liveCh);
		}
		if (liveBand[0] != '\0') {
			snprintf(rfBand, sizeof(rfBand), "%s", liveBand);
		}
		if (websReadProcFirstLine("/proc/sys/dev/mtlk/wlan0/ChannelBonding", liveBond, sizeof(liveBond))) {
			snprintf(bonding, sizeof(bonding), "%s", liveBond);
		}
	}
	MT_Get_Param("NonProc_WPS_ActivateWPS", wpsMode, sizeof(wpsMode) - 1);
	if (wpsMode[0] == '\0') {
		MT_Get_Param("WPS_Mode", wpsMode, sizeof(wpsMode) - 1);
	}
	jsonEscapeCopy(essidEsc, sizeof(essidEsc), essidRaw);
	jsonEscapeCopy(channelEsc, sizeof(channelEsc), channel);
	jsonEscapeCopy(netModeEsc, sizeof(netModeEsc), netMode);
	jsonEscapeCopy(bondingEsc, sizeof(bondingEsc), bonding);
	jsonEscapeCopy(authEsc, sizeof(authEsc), auth);
	jsonEscapeCopy(secModeEsc, sizeof(secModeEsc), secMode);
	jsonEscapeCopy(rfBandEsc, sizeof(rfBandEsc), rfBand);
	jsonEscapeCopy(wpsModeEsc, sizeof(wpsModeEsc), wpsMode);

	fp = fopen("/proc/net/dev", "r");
	if (fp != NULL) {
		while (fgets(line, sizeof(line), fp) != NULL) {
			char *p = strchr(line, ':');
			if (p != NULL) {
				unsigned long rxB = 0, rxP = 0, txB = 0, txP = 0;
				*p = '\0';
				if (sscanf(p + 1, "%lu %lu %*u %*u %*u %*u %*u %*u %lu %lu",
						&rxB, &rxP, &txB, &txP) == 4) {
					char *ifn = line;
					while (*ifn == ' ' || *ifn == '\t') {
						ifn++;
					}
					if (strcmp(ifn, "wlan0") == 0) {
						wlanRxB = rxB; wlanRxP = rxP; wlanTxB = txB; wlanTxP = txP;
					} else if (strcmp(ifn, "eth0") == 0) {
						ethRxB = rxB; ethRxP = rxP; ethTxB = txB; ethTxP = txP;
					}
				}
			}
		}
		fclose(fp);
	}

	snprintf(body, sizeof(gApiBody),
		"{\"essid\":\"%s\",\"channel\":\"%s\",\"network_mode\":\"%s\","
		"\"channel_bonding\":\"%s\",\"authentication\":\"%s\",\"security_mode\":\"%s\","
		"\"rf_band\":\"%s\",\"wps_mode\":\"%s\","
		"\"wlan0\":{\"rx_bytes\":%lu,\"rx_packets\":%lu,\"tx_bytes\":%lu,\"tx_packets\":%lu},"
		"\"eth0\":{\"rx_bytes\":%lu,\"rx_packets\":%lu,\"tx_bytes\":%lu,\"tx_packets\":%lu}}\n",
		essidEsc, channelEsc, netModeEsc, bondingEsc, authEsc, secModeEsc, rfBandEsc, wpsModeEsc,
		wlanRxB, wlanRxP, wlanTxB, wlanTxP,
		ethRxB, ethRxP, ethTxB, ethTxP);
	body[sizeof(gApiBody) - 1] = '\0';
	sendJsonResponse(wp, 200, body);
}

static void handleApiState(webs_t wp)
{
	api_dynbuf_t db;
	char netType[16], brMode[16], loopBr[16], macClone[32];
	char dhEn[16], dhSt[32], dhEnd[32], dhSub[32], dhLt[24], dhDom[64], dhD1[32], dhD2[32];
	char aclMode[16];
	char rfMaxC[16], rfBcn[16], rfDtim[16], rfRts[16], rfSp[16], rfSs[16], rfStbc[16], rfSgi[16], rfSka[24];
	char qosEn[16], qosDn[24], qosUp[24];
	char ddEn[16], ddPv[32], ddHn[128], ddUn[64], ddPw[128], ddTk[128], ddCu[256], ddIv[24], ddSt[256];
	char wdEn[16], wdTg[96], wdIv[24], wdMf[16], wdAc[24];
	char tzVal[64], nowStr[64], tsLog[256], ledNight[16];
	char rtMode[24], rtProto[24], rtWif[16], rtWip[32], rtWmk[32], rtWgw[32], rtWd1[32], rtWd2[32], rtWmtu[16];
	char fwSpi[16], fwPing[16], fwMgmt[16], fwSsh[16], fwMss[16], fwDmz[32];
	char lwIp[32], lwMk[32], lwGw[32], lwDn[96], liveDn1[32], liveDn2[32];
	char sshConfEn[16], telConfEn[16], upnpConfEn[16], sshjConfEn[16], sshjUser[64], sshjHost[64];
	char flashErr[160];
	char *aclRaw, *wdLog, *sshKeys, *rcLocal;
	unsigned long jffsTotalKb = 0, jffsUsedKb = 0;
	int jffsPct = 0;
	struct statfs sfs;
	int hasUdhcpd = 0, hasDropbear = 0, hasTelnetd = 0, hasUpnpd = 0;
	int hasDdns = 0, hasWatchdog = 0, hasSshjWd = 0, hasSshjCli = 0;
	int listenSsh = 0, listenTel = 0, estabRemSsh = 0;
	int ddRunning = 0, wdRunning = 0, hasVlan = 0, hasNat = 0, ctCnt = 0;
	int curSsh = 0, curTel = 0, curUpnp = 0, sshjWd = 0, sshjProc = 0, sshjRun = 0, sshjAct = 0;
	time_t nowT;
	struct tm tmBuf;
	size_t alen;

	aclRaw = (char *)calloc(1, 1024);
	wdLog = (char *)calloc(1, 2048);
	sshKeys = (char *)calloc(1, 4200);
	rcLocal = (char *)calloc(1, 4200);
	dynInit(&db, 16384);
	if (db.oom || !aclRaw || !wdLog || !sshKeys || !rcLocal) {
		free(aclRaw);
		free(wdLog);
		free(sshKeys);
		free(rcLocal);
		free(db.data);
		sendJsonResponse(wp, 500, "{\"status\":\"error\",\"message\":\"out_of_memory\"}\n");
		return;
	}

	scanLiveProcAndTcp(&hasUdhcpd, &hasDropbear, &hasTelnetd, &hasUpnpd,
		&hasDdns, &hasWatchdog, &hasSshjWd, &hasSshjCli,
		&listenSsh, &listenTel, &estabRemSsh);

	websGetParamOrDef("network_type", "2", netType, sizeof(netType));
	websGetParamOrDef("BridgeMode", "4", brMode, sizeof(brMode));
	websGetParamOrDef("LoopBreakingEnabled", "0", loopBr, sizeof(loopBr));
	websGetParamOrDef("MacCloningAddr", "0", macClone, sizeof(macClone));

	websGetParamOrDef("DHCPDEnabled", "1", dhEn, sizeof(dhEn));
	websGetParamOrDef("DHCPDStartAddress", "192.168.1.10", dhSt, sizeof(dhSt));
	websGetParamOrDef("DHCPDEndAddress", "192.168.1.20", dhEnd, sizeof(dhEnd));
	websGetParamOrDef("DHCPDSubnet", "255.255.255.0", dhSub, sizeof(dhSub));
	websGetParamOrDef("DHCPDLeaseTime", "864000", dhLt, sizeof(dhLt));
	websGetParamOrDef("DHCPDDomain", "Local", dhDom, sizeof(dhDom));
	websGetParamOrDef("DHCPDDNS1", "1.1.1.1", dhD1, sizeof(dhD1));
	websGetParamOrDef("DHCPDDNS2", "8.8.8.8", dhD2, sizeof(dhD2));

	if (!websReadProcFirstLine("/proc/sys/dev/mtlk/wlan0/AclMode", aclMode, sizeof(aclMode))) {
		websGetParamOrDef("AclMode", "0", aclMode, sizeof(aclMode));
	}
	if (!websReadFileTrimmed("/proc/sys/dev/mtlk/wlan0/ACL", aclRaw, 1024, 1)) {
		websGetParamOrDef("ACL", "", aclRaw, 1024);
	} else {
		for (alen = 0; aclRaw[alen] != '\0'; alen++) {
			if (aclRaw[alen] == '\r' || aclRaw[alen] == '\n') {
				aclRaw[alen] = ' ';
			}
		}
	}

	if (!websReadProcFirstLine("/proc/sys/dev/mtlk/wlan0/MaxConnections", rfMaxC, sizeof(rfMaxC))) {
		websGetParamOrDef("MaxConnections", "16", rfMaxC, sizeof(rfMaxC));
	}
	if (!websReadProcFirstLine("/proc/sys/dev/mtlk/wlan0/BeaconPeriod", rfBcn, sizeof(rfBcn))) {
		websGetParamOrDef("BeaconPeriod", "100", rfBcn, sizeof(rfBcn));
	}
	if (!websReadProcFirstLine("/proc/sys/dev/mtlk/wlan0/DTIMPeriod", rfDtim, sizeof(rfDtim))) {
		websGetParamOrDef("DTIMPeriod", "5", rfDtim, sizeof(rfDtim));
	}
	readLiveWlanRts(rfRts, sizeof(rfRts));
	if (!websReadProcFirstLine("/proc/sys/dev/mtlk/wlan0/ShortPreamble", rfSp, sizeof(rfSp))) {
		websGetParamOrDef("ShortPreamble", "1", rfSp, sizeof(rfSp));
	}
	if (!websReadProcFirstLine("/proc/sys/dev/mtlk/wlan0/ShortSlotTimeOptionEnabled", rfSs, sizeof(rfSs))) {
		websGetParamOrDef("ShortSlotTimeOptionEnabled", "1", rfSs, sizeof(rfSs));
	}
	if (!websReadProcFirstLine("/proc/sys/dev/mtlk/wlan0/STBC", rfStbc, sizeof(rfStbc))) {
		websGetParamOrDef("STBC", "0", rfStbc, sizeof(rfStbc));
	}
	if (!websReadProcFirstLine("/proc/sys/dev/mtlk/wlan0/ShortCyclicPrefix", rfSgi, sizeof(rfSgi))) {
		websGetParamOrDef("ShortCyclicPrefix", "0", rfSgi, sizeof(rfSgi));
	}
	if (!websReadProcFirstLine("/proc/sys/dev/mtlk/wlan0/StaKeepaliveTimeout", rfSka, sizeof(rfSka))) {
		websGetParamOrDef("StaKeepaliveTimeout", "60000", rfSka, sizeof(rfSka));
	}

	websReadKvFromFile("/mnt/jffs2/qos.conf", "ENABLED", "0", qosEn, sizeof(qosEn));
	websReadKvFromFile("/mnt/jffs2/qos.conf", "DOWN_KBPS", "0", qosDn, sizeof(qosDn));
	websReadKvFromFile("/mnt/jffs2/qos.conf", "UP_KBPS", "0", qosUp, sizeof(qosUp));

	websReadKvFromFile("/mnt/jffs2/ddns.conf", "ENABLED", "0", ddEn, sizeof(ddEn));
	websReadKvFromFile("/mnt/jffs2/ddns.conf", "PROVIDER", "noip", ddPv, sizeof(ddPv));
	websReadKvFromFile("/mnt/jffs2/ddns.conf", "HOSTNAME", "", ddHn, sizeof(ddHn));
	websReadKvFromFile("/mnt/jffs2/ddns.conf", "USERNAME", "", ddUn, sizeof(ddUn));
	websReadKvFromFile("/mnt/jffs2/ddns.conf", "PASSWORD", "", ddPw, sizeof(ddPw));
	websReadKvFromFile("/mnt/jffs2/ddns.conf", "TOKEN", "", ddTk, sizeof(ddTk));
	websReadKvFromFile("/mnt/jffs2/ddns.conf", "CUSTOM_URL", "", ddCu, sizeof(ddCu));
	websReadKvFromFile("/mnt/jffs2/ddns.conf", "INTERVAL", "600", ddIv, sizeof(ddIv));
	websReadFileTrimmed("/tmp/ddns.status", ddSt, sizeof(ddSt), 0);
	ddRunning = (websIsPidFileAlive("/tmp/ddns_updater.pid") || hasDdns) ? 1 : 0;

	websReadKvFromFile("/mnt/jffs2/watchdog.conf", "ENABLED", "0", wdEn, sizeof(wdEn));
	websReadKvFromFile("/mnt/jffs2/watchdog.conf", "TARGET", "1.1.1.1", wdTg, sizeof(wdTg));
	websReadKvFromFile("/mnt/jffs2/watchdog.conf", "INTERVAL", "60", wdIv, sizeof(wdIv));
	websReadKvFromFile("/mnt/jffs2/watchdog.conf", "MAX_FAIL", "5", wdMf, sizeof(wdMf));
	websReadKvFromFile("/mnt/jffs2/watchdog.conf", "ACTION", "recover", wdAc, sizeof(wdAc));
	websReadFileTrimmed("/tmp/watchdog.log", wdLog, 2048, 0);
	wdRunning = (websIsPidFileAlive("/tmp/net_watchdog.pid") || hasWatchdog) ? 1 : 0;

	if (!websReadFileTrimmed("/etc/TZ", tzVal, sizeof(tzVal), 1)) {
		websReadFileTrimmed("/mnt/jffs2/tz.conf", tzVal, sizeof(tzVal), 1);
	}
	if (tzVal[0] != '\0') {
		/* Guard setenv() because uClibc leaks old environ string on every replace */
		const char *curTz = getenv("TZ");
		if (curTz == NULL || strcmp(curTz, tzVal) != 0) {
			setenv("TZ", tzVal, 1);
			tzset();
		}
	}
	nowStr[0] = '\0';
	nowT = time(NULL);
	if (localtime_r(&nowT, &tmBuf) != NULL) {
		strftime(nowStr, sizeof(nowStr), "%Y-%m-%d %H:%M:%S %Z", &tmBuf);
	}
	websReadFileTrimmed("/tmp/timesync.log", tsLog, sizeof(tsLog), 0);
	websReadKvFromFile("/mnt/jffs2/led.conf", "NIGHT_MODE", "0", ledNight, sizeof(ledNight));
	hasVlan = (access("/lib/modules/2.6.16-star/net/8021q.ko", F_OK) == 0) ? 1 : 0;
	if (!websReadFileTrimmed("/mnt/jffs2/dropbear/authorized_keys", sshKeys, 4200, 0)) {
		websReadFileTrimmed("/root/.ssh/authorized_keys", sshKeys, 4200, 0);
	}
	websReadFileTrimmed("/mnt/jffs2/rc.local", rcLocal, 4200, 0);

	websReadKvFromFile("/mnt/jffs2/router.conf", "ROUTER_MODE", "bridge", rtMode, sizeof(rtMode));
	websReadKvFromFile("/mnt/jffs2/router.conf", "WAN_PROTO", "dhcp", rtProto, sizeof(rtProto));
	websReadKvFromFile("/mnt/jffs2/router.conf", "WAN_IP", "", rtWip, sizeof(rtWip));
	websReadKvFromFile("/mnt/jffs2/router.conf", "WAN_MASK", "255.255.255.0", rtWmk, sizeof(rtWmk));
	websReadKvFromFile("/mnt/jffs2/router.conf", "WAN_GW", "", rtWgw, sizeof(rtWgw));
	websReadKvFromFile("/mnt/jffs2/router.conf", "WAN_DNS1", "1.1.1.1", rtWd1, sizeof(rtWd1));
	websReadKvFromFile("/mnt/jffs2/router.conf", "WAN_DNS2", "8.8.8.8", rtWd2, sizeof(rtWd2));
	websReadKvFromFile("/mnt/jffs2/router.conf", "WAN_MTU", "1500", rtWmtu, sizeof(rtWmtu));
	websReadKvFromFile("/mnt/jffs2/router.conf", "SPI", "1", fwSpi, sizeof(fwSpi));
	websReadKvFromFile("/mnt/jffs2/router.conf", "WAN_PING", "0", fwPing, sizeof(fwPing));
	websReadKvFromFile("/mnt/jffs2/router.conf", "WAN_MGMT", "0", fwMgmt, sizeof(fwMgmt));
	websReadKvFromFile("/mnt/jffs2/router.conf", "WAN_SSH", "0", fwSsh, sizeof(fwSsh));
	websReadKvFromFile("/mnt/jffs2/router.conf", "TCPMSS", "1", fwMss, sizeof(fwMss));
	websReadKvFromFile("/mnt/jffs2/router.conf", "DMZ_IP", "", fwDmz, sizeof(fwDmz));

	if (strcmp(rtMode, "wisp") == 0) {
		snprintf(rtWif, sizeof(rtWif), "wlan0");
	} else if (strcmp(rtMode, "router") == 0) {
		snprintf(rtWif, sizeof(rtWif), "eth0");
	} else {
		rtWif[0] = '\0';
	}

	websReadKvFromFile("/tmp/wan_status.conf", "WAN_IP", "", lwIp, sizeof(lwIp));
	websReadKvFromFile("/tmp/wan_status.conf", "WAN_MASK", "", lwMk, sizeof(lwMk));
	websReadKvFromFile("/tmp/wan_status.conf", "WAN_GW", "", lwGw, sizeof(lwGw));
	websReadKvFromFile("/tmp/wan_status.conf", "WAN_DNS", "", lwDn, sizeof(lwDn));
	if (rtWif[0] != '\0') {
		char ifIp[32], ifMk[32];
		getIfaceIpv4AndMask(rtWif, ifIp, sizeof(ifIp), ifMk, sizeof(ifMk));
		if (ifIp[0] != '\0') {
			snprintf(lwIp, sizeof(lwIp), "%s", ifIp);
		}
		if (ifMk[0] != '\0') {
			snprintf(lwMk, sizeof(lwMk), "%s", ifMk);
		}
	}
	{
		char ifGw[32];
		readLiveDefaultGw(ifGw, sizeof(ifGw));
		if (ifGw[0] != '\0') {
			snprintf(lwGw, sizeof(lwGw), "%s", ifGw);
		}
	}
	readLiveResolvDns(liveDn1, sizeof(liveDn1), liveDn2, sizeof(liveDn2));
	if (liveDn1[0] != '\0') {
		if (liveDn2[0] != '\0') {
			snprintf(lwDn, sizeof(lwDn), "%s, %s", liveDn1, liveDn2);
		} else {
			snprintf(lwDn, sizeof(lwDn), "%s", liveDn1);
		}
	}

	hasNat = (access("/sbin/mini-nat", X_OK) == 0 && access("/proc/net/ip_conntrack", R_OK) == 0) ? 1 : 0;
	ctCnt = (access("/proc/net/ip_conntrack", R_OK) == 0) ? websCountFileLines("/proc/net/ip_conntrack") : 0;

	if (statfs("/mnt/jffs2", &sfs) == 0 && sfs.f_blocks > 0) {
		unsigned long bsize = (unsigned long)sfs.f_bsize;
		jffsTotalKb = (unsigned long)(((unsigned long long)sfs.f_blocks * bsize) / 1024ULL);
		if (sfs.f_blocks >= sfs.f_bfree) {
			jffsUsedKb = (unsigned long)(((unsigned long long)(sfs.f_blocks - sfs.f_bfree) * bsize) / 1024ULL);
		}
		jffsPct = (int)((jffsTotalKb > 0) ? ((jffsUsedKb * 100UL) / jffsTotalKb) : 0);
	}
	websReadFileTrimmed("/tmp/config_save.err", flashErr, sizeof(flashErr), 1);

	websReadKvFromSysConf("SSH_Enabled", "1", sshConfEn, sizeof(sshConfEn));
	websReadKvFromSysConf("Telnet_Enabled", "0", telConfEn, sizeof(telConfEn));
	websReadKvFromSysConf("UPnP_Enabled", "0", upnpConfEn, sizeof(upnpConfEn));
	websReadKvFromSysConf("SSHJ_Enabled", "0", sshjConfEn, sizeof(sshjConfEn));
	websReadKvFromSysConf("SSHJ_User", "", sshjUser, sizeof(sshjUser));
	if (!websIsValidIdentStr(sshjUser, 1, 48)) {
		sshjUser[0] = '\0';
	}
	websReadKvFromSysConf("SSHJ_Host", "wap610n", sshjHost, sizeof(sshjHost));
	if (!websIsValidIdentStr(sshjHost, 1, 32)) {
		snprintf(sshjHost, sizeof(sshjHost), "wap610n");
	}
	curSsh = (listenSsh || hasDropbear) ? 1 : 0;
	curTel = (listenTel || hasTelnetd) ? 1 : 0;
	curUpnp = hasUpnpd ? 1 : 0;
	sshjWd = (websIsPidFileAlive("/tmp/sshj_tunnel.pid") || hasSshjWd) ? 1 : 0;
	sshjProc = (websIsPidFileAlive("/tmp/sshj_ssh.pid") || hasSshjCli) ? 1 : 0;
	sshjRun = (sshjProc && estabRemSsh) ? 1 : 0;
	sshjAct = (strcmp(sshjConfEn, "1") == 0 || sshjRun || sshjWd || sshjProc) ? 1 : 0;

	DYN_LIT(&db, "{\"status\":\"success\",\"opmode\":{\"network_type\":");
	dynAppendJsonStr(&db, netType);
	DYN_LIT(&db, ",\"bridge_mode\":");
	dynAppendJsonStr(&db, brMode);
	DYN_LIT(&db, ",\"loop_breaking\":");
	dynAppendJsonStr(&db, loopBr);
	DYN_LIT(&db, ",\"mac_cloning_addr\":");
	dynAppendJsonStr(&db, macClone);

	DYN_LIT(&db, "},\"dhcp\":{\"enabled\":");
	dynAppendJsonStr(&db, dhEn);
	DYN_LIT(&db, ",\"start\":");
	dynAppendJsonStr(&db, dhSt);
	DYN_LIT(&db, ",\"end\":");
	dynAppendJsonStr(&db, dhEnd);
	DYN_LIT(&db, ",\"subnet\":");
	dynAppendJsonStr(&db, dhSub);
	DYN_LIT(&db, ",\"lease_time\":");
	dynAppendJsonStr(&db, dhLt);
	DYN_LIT(&db, ",\"domain\":");
	dynAppendJsonStr(&db, dhDom);
	DYN_LIT(&db, ",\"dns1\":");
	dynAppendJsonStr(&db, dhD1);
	DYN_LIT(&db, ",\"dns2\":");
	dynAppendJsonStr(&db, dhD2);
	dynAppendFmt(&db, ",\"running\":%d,\"static_leases\":", hasUdhcpd);
	appendJsonLinesFile(&db, "/mnt/jffs2/dhcp_static.conf");
	DYN_LIT(&db, ",\"active_leases\":");
	appendActiveLeasesJson(&db);

	DYN_LIT(&db, "},\"acl\":{\"mode\":");
	dynAppendJsonStr(&db, aclMode);
	DYN_LIT(&db, ",\"raw\":");
	dynAppendJsonStr(&db, aclRaw);

	DYN_LIT(&db, "},\"rf\":{\"max_conn\":");
	dynAppendJsonStr(&db, rfMaxC);
	DYN_LIT(&db, ",\"beacon\":");
	dynAppendJsonStr(&db, rfBcn);
	DYN_LIT(&db, ",\"dtim\":");
	dynAppendJsonStr(&db, rfDtim);
	DYN_LIT(&db, ",\"rts\":");
	dynAppendJsonStr(&db, rfRts);
	DYN_LIT(&db, ",\"short_preamble\":");
	dynAppendJsonStr(&db, rfSp);
	DYN_LIT(&db, ",\"short_slot\":");
	dynAppendJsonStr(&db, rfSs);
	DYN_LIT(&db, ",\"stbc\":");
	dynAppendJsonStr(&db, rfStbc);
	DYN_LIT(&db, ",\"short_gi\":");
	dynAppendJsonStr(&db, rfSgi);
	DYN_LIT(&db, ",\"sta_ka_to\":");
	dynAppendJsonStr(&db, rfSka);

	DYN_LIT(&db, "},\"routes\":");
	appendJsonLinesFile(&db, "/mnt/jffs2/routes.conf");
	DYN_LIT(&db, ",\"vlans\":");
	appendJsonLinesFile(&db, "/mnt/jffs2/vlan.conf");

	DYN_LIT(&db, ",\"router\":{\"mode\":");
	dynAppendJsonStr(&db, rtMode);
	DYN_LIT(&db, ",\"wan_proto\":");
	dynAppendJsonStr(&db, rtProto);
	DYN_LIT(&db, ",\"wan_if\":");
	dynAppendJsonStr(&db, rtWif);
	DYN_LIT(&db, ",\"wan_ip\":");
	dynAppendJsonStr(&db, rtWip);
	DYN_LIT(&db, ",\"wan_mask\":");
	dynAppendJsonStr(&db, rtWmk);
	DYN_LIT(&db, ",\"wan_gw\":");
	dynAppendJsonStr(&db, rtWgw);
	DYN_LIT(&db, ",\"wan_dns1\":");
	dynAppendJsonStr(&db, rtWd1);
	DYN_LIT(&db, ",\"wan_dns2\":");
	dynAppendJsonStr(&db, rtWd2);
	DYN_LIT(&db, ",\"wan_mtu\":");
	dynAppendJsonStr(&db, rtWmtu);
	DYN_LIT(&db, ",\"spi\":");
	dynAppendJsonStr(&db, fwSpi);
	DYN_LIT(&db, ",\"wan_ping\":");
	dynAppendJsonStr(&db, fwPing);
	DYN_LIT(&db, ",\"wan_mgmt\":");
	dynAppendJsonStr(&db, fwMgmt);
	DYN_LIT(&db, ",\"wan_ssh\":");
	dynAppendJsonStr(&db, fwSsh);
	DYN_LIT(&db, ",\"tcpmss\":");
	dynAppendJsonStr(&db, fwMss);
	DYN_LIT(&db, ",\"dmz_ip\":");
	dynAppendJsonStr(&db, fwDmz);
	DYN_LIT(&db, ",\"live_wan_ip\":");
	dynAppendJsonStr(&db, lwIp);
	DYN_LIT(&db, ",\"live_wan_mask\":");
	dynAppendJsonStr(&db, lwMk);
	DYN_LIT(&db, ",\"live_wan_gw\":");
	dynAppendJsonStr(&db, lwGw);
	DYN_LIT(&db, ",\"live_wan_dns\":");
	dynAppendJsonStr(&db, lwDn);
	dynAppendFmt(&db, ",\"has_nat\":%d,\"conntrack_count\":%d,\"portfwd\":", hasNat, ctCnt);
	appendJsonLinesFile(&db, "/mnt/jffs2/portfwd.conf");

	DYN_LIT(&db, "},\"qos\":{\"enabled\":");
	dynAppendJsonStr(&db, qosEn);
	DYN_LIT(&db, ",\"down_kbps\":");
	dynAppendJsonStr(&db, qosDn);
	DYN_LIT(&db, ",\"up_kbps\":");
	dynAppendJsonStr(&db, qosUp);

	DYN_LIT(&db, "},\"ddns\":{\"enabled\":");
	dynAppendJsonStr(&db, ddEn);
	DYN_LIT(&db, ",\"provider\":");
	dynAppendJsonStr(&db, ddPv);
	DYN_LIT(&db, ",\"hostname\":");
	dynAppendJsonStr(&db, ddHn);
	DYN_LIT(&db, ",\"username\":");
	dynAppendJsonStr(&db, ddUn);
	dynAppendFmt(&db, ",\"has_pass\":%d,\"has_token\":%d,\"custom_url\":",
		(ddPw[0] != '\0') ? 1 : 0, (ddTk[0] != '\0') ? 1 : 0);
	dynAppendJsonStr(&db, ddCu);
	DYN_LIT(&db, ",\"interval\":");
	dynAppendJsonStr(&db, ddIv);
	dynAppendFmt(&db, ",\"running\":%d,\"status\":", ddRunning);
	dynAppendJsonStr(&db, ddSt);

	DYN_LIT(&db, "},\"watchdog\":{\"enabled\":");
	dynAppendJsonStr(&db, wdEn);
	DYN_LIT(&db, ",\"target\":");
	dynAppendJsonStr(&db, wdTg);
	DYN_LIT(&db, ",\"interval\":");
	dynAppendJsonStr(&db, wdIv);
	DYN_LIT(&db, ",\"max_fail\":");
	dynAppendJsonStr(&db, wdMf);
	DYN_LIT(&db, ",\"action\":");
	dynAppendJsonStr(&db, wdAc);
	dynAppendFmt(&db, ",\"running\":%d,\"log\":", wdRunning);
	dynAppendJsonStr(&db, wdLog);

	DYN_LIT(&db, "},\"system\":{\"tz\":");
	dynAppendJsonStr(&db, tzVal);
	DYN_LIT(&db, ",\"now\":");
	dynAppendJsonStr(&db, nowStr);
	DYN_LIT(&db, ",\"timesync_log\":");
	dynAppendJsonStr(&db, tsLog);
	DYN_LIT(&db, ",\"led_night\":");
	dynAppendJsonStr(&db, ledNight);
	dynAppendFmt(&db, ",\"has_vlan_mod\":%d,\"jffs_used_kb\":%lu,\"jffs_total_kb\":%lu,\"jffs_pct\":%d,\"flash_save_err\":",
		hasVlan, jffsUsedKb, jffsTotalKb, jffsPct);
	dynAppendJsonStr(&db, flashErr);
	DYN_LIT(&db, ",\"ssh_keys\":");
	dynAppendJsonStr(&db, sshKeys);
	DYN_LIT(&db, ",\"rc_local\":");
	dynAppendJsonStr(&db, rcLocal);

	dynAppendFmt(&db, "},\"remote\":{\"ssh\":%d,\"telnet\":%d,\"upnp\":%d,"
		"\"sshj\":%d,\"sshj_running\":%d,\"sshj_watchdog\":%d,\"sshj_user\":",
		curSsh, curTel, curUpnp, sshjAct, sshjRun, sshjWd);
	dynAppendJsonStr(&db, sshjUser);
	DYN_LIT(&db, ",\"sshj_host\":");
	dynAppendJsonStr(&db, sshjHost);
	DYN_LIT(&db, "}}\n");

	free(aclRaw);
	free(wdLog);
	free(sshKeys);
	free(rcLocal);
	if (db.oom || db.data == NULL) {
		free(db.data);
		sendJsonResponse(wp, 500, "{\"status\":\"error\",\"message\":\"out_of_memory\"}\n");
		return;
	}
	sendJsonResponse(wp, 200, db.data);
	free(db.data);
}

int websApiHandler(webs_t wp, char_t *urlPrefix, char_t *webDir,
	int arg, char_t *url, char_t *path, char_t *query)
{
	(void)urlPrefix;
	(void)webDir;
	(void)arg;
	(void)url;
	(void)query;

	if (path == NULL) {
		return 0;
	}

	websSyncConfigFromDiskIfChanged();

	if (strcmp(path, "/api/status.json") == 0) {
		handleApiStatus(wp);
		return 1;
	}
	if (strcmp(path, "/api/config.json") == 0) {
		handleApiConfig(wp);
		return 1;
	}
	if (strcmp(path, "/api/wmm.json") == 0) {
		handleApiWmm(wp);
		return 1;
	}
	if (strcmp(path, "/api/clients.json") == 0) {
		handleApiClients(wp);
		return 1;
	}
	if (strcmp(path, "/api/wifi.json") == 0) {
		handleApiWifi(wp);
		return 1;
	}
	if (strcmp(path, "/api/state.json") == 0) {
		handleApiState(wp);
		return 1;
	}

	sendJsonResponse(wp, 404, "{\"error\":\"not_found\"}\n");
	return 1;
}
