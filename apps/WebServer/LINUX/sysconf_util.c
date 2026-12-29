/*
 * sysconf_util.c -- Configuration file I/O, input validation, and process-busy
 *                   helpers for the WAP610N GoAhead WebServer.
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
#include <errno.h>
#include "../mt_validation.h"
#include "../management.h"
#include "../utils.h"

/* Jacky.Yang 11-Feb-2009, for limitation apply process. */
int waitOtherProcess = 0;
time_t waitOtherProcessSince = 0;

long websReadMonotonicSec(void)
{
	FILE *fp;
	long up = 0;

	fp = fopen("/proc/uptime", "r");
	if (fp != NULL) {
		if (fscanf(fp, "%ld", &up) != 1) {
			up = 0;
		}
		fclose(fp);
	}
	return (up > 0) ? up : (long)time(NULL);
}

void websCloseInheritedFds(void)
{
	long maxFd;
	int fd;

	signal(SIGCHLD, SIG_DFL);
	signal(SIGPIPE, SIG_DFL);
	maxFd = sysconf(_SC_OPEN_MAX);
	if (maxFd < 256L) {
		maxFd = 256L;
	} else if (maxFd > 1024L) {
		maxFd = 1024L;
	}
	for (fd = 3; fd < (int)maxFd; fd++) {
		close(fd);
	}
}

static long readMonotonicSec(void)
{
	return websReadMonotonicSec();
}

int isWaitOtherProcessBusy(void)
{
	long nowMono = readMonotonicSec();
	if (waitOtherProcess != 0 && waitOtherProcessSince > 0 &&
	    (nowMono - (long)waitOtherProcessSince) > 120L) {
		waitOtherProcess = 0;
		waitOtherProcessSince = 0;
		unlink("/var/old_web_pid");
	}
	return waitOtherProcess;
}

void setWaitOtherProcess(int busy)
{
	waitOtherProcess = busy ? 1 : 0;
	waitOtherProcessSince = busy ? (time_t)readMonotonicSec() : 0;
}

void websCopyFormVar(webs_t wp, char_t *name, char *dst, size_t dstSize)
{
	char_t *val;

	if (dst == NULL || dstSize == 0) {
		return;
	}
	dst[0] = '\0';
	val = websGetVar(wp, name, T(""));
	if (val != NULL && val[0] != '\0') {
		snprintf(dst, dstSize, "%s", val);
		dst[dstSize - 1] = '\0';
	}
}

int websIsAllHexDigits(const char *s)
{
	const char *p;

	if (s == NULL || *s == '\0') {
		return 0;
	}
	for (p = s; *p != '\0'; p++) {
		if (!((*p >= '0' && *p <= '9') ||
		      (*p >= 'a' && *p <= 'f') ||
		      (*p >= 'A' && *p <= 'F'))) {
			return 0;
		}
	}
	return 1;
}

void websFormatWepKeyParam(const char *inKey, char *outKey, size_t outSize)
{
	size_t len;

	if (outKey == NULL || outSize == 0) {
		return;
	}
	outKey[0] = '\0';
	if (inKey == NULL || inKey[0] == '\0') {
		return;
	}
	len = strlen(inKey);
	if ((len == 10 || len == 26) && websIsAllHexDigits(inKey)) {
		snprintf(outKey, outSize, "0x%s", inKey);
	} else {
		snprintf(outKey, outSize, "%s", inKey);
	}
	outKey[outSize - 1] = '\0';
}

int websReadConfValueExact(const char *path, const char *key,
	char *out, size_t outSize)
{
	FILE *fp;
	char line[256];
	size_t keyLen;
	int found = 0;

	if (path == NULL || key == NULL || out == NULL || outSize == 0) {
		return 0;
	}
	keyLen = strlen(key);
	fp = fopen(path, "r");
	if (fp == NULL) {
		return 0;
	}
	while (fgets(line, sizeof(line), fp) != NULL) {
		char *p = line;
		while (*p == ' ' || *p == '\t') {
			p++;
		}
		if (strncmp(p, key, keyLen) == 0) {
			char *eq = p + keyLen;
			while (*eq == ' ' || *eq == '\t') {
				eq++;
			}
			if (*eq == '=') {
				char *val = eq + 1;
				size_t len;
				while (*val == ' ' || *val == '\t') {
					val++;
				}
				snprintf(out, outSize, "%s", val);
				len = strlen(out);
				while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r' ||
				                   out[len - 1] == ' ' || out[len - 1] == '\t')) {
					out[--len] = '\0';
				}
				found = 1;
			}
		}
	}
	fclose(fp);
	return found;
}

void websPreserveCustomSysConfKeys(void)
{
	static const char * const keys[8] = {
		"SSH_Enabled",
		"Telnet_Enabled",
		"WirelessMgmtEnabled",
		"UPnP_Enabled",
		"SSHJ_Enabled",
		"SSHJ_User",
		"SSHJ_Host",
		"BCL_Enabled"
	};
	static const char * const defaults[8] = {
		"1",
		"0",
		"1",
		"0",
		"0",
		"",
		"wap610n",
		"0"
	};
	char vals[8][64];
	int i;
	FILE *fp;

	for (i = 0; i < 8; i++) {
		if (!websReadConfValueExact("/tmp/sys.conf", keys[i], vals[i], sizeof(vals[i]))) {
			snprintf(vals[i], sizeof(vals[i]), "%s", defaults[i]);
		}
	}
	fp = fopen("/mnt/jffs2/sys.conf", "a");
	if (fp != NULL) {
		for (i = 0; i < 8; i++) {
			char existing[64];
			if (!websReadConfValueExact("/mnt/jffs2/sys.conf", keys[i], existing, sizeof(existing))) {
				fprintf(fp, "%s = %s\n", keys[i], vals[i]);
			}
		}
		fclose(fp);
	}
}

int websIsSafeConfigText(const char *s, size_t maxLen)
{
	size_t len = 0;

	if (s == NULL) {
		return 0;
	}
	while (s[len] != '\0') {
		unsigned char c = (unsigned char)s[len];
		if (c < 0x20 || c == 0x7f) {
			return 0;
		}
		len++;
		if (len > maxLen) {
			return 0;
		}
	}
	return 1;
}

int websIsValidIdentStr(const char *s, size_t minLen, size_t maxLen)
{
	size_t len = 0;

	if (s == NULL) {
		return 0;
	}
	while (s[len] != '\0') {
		unsigned char c = (unsigned char)s[len];
		if (!((c >= 'A' && c <= 'Z') ||
		      (c >= 'a' && c <= 'z') ||
		      (c >= '0' && c <= '9') ||
		      c == '-' || c == '_')) {
			return 0;
		}
		len++;
		if (len > maxLen) {
			return 0;
		}
	}
	return (len >= minLen);
}

int websIsValidHostName(const char *s)
{
	size_t len = 0;

	if (s == NULL) {
		return 0;
	}
	while (s[len] != '\0') {
		unsigned char c = (unsigned char)s[len];
		if (!((c >= 'A' && c <= 'Z') ||
		      (c >= 'a' && c <= 'z') ||
		      (c >= '0' && c <= '9') ||
		      c == '-')) {
			return 0;
		}
		len++;
		if (len > 32) {
			return 0;
		}
	}
	return (len >= 1);
}

int websIsValidIpv4(const char *s)
{
	int dots = 0;
	const char *p;

	if (s == NULL || *s == '\0') {
		return 0;
	}
	p = s;
	while (*p != '\0') {
		int val = 0;
		int digits = 0;
		while (*p >= '0' && *p <= '9') {
			val = val * 10 + (*p - '0');
			digits++;
			if (digits > 3 || val > 255) {
				return 0;
			}
			p++;
		}
		if (digits == 0) {
			return 0;
		}
		if (*p == '.') {
			dots++;
			if (dots > 3) {
				return 0;
			}
			p++;
			if (*p == '\0') {
				return 0;
			}
		} else if (*p != '\0') {
			return 0;
		}
	}
	return (dots == 3);
}

int websIsValidDigitsRange(const char *s, long minVal, long maxVal)
{
	size_t len = 0;
	char *endp = NULL;
	long val;

	if (s == NULL || *s == '\0') {
		return 0;
	}
	while (s[len] != '\0') {
		if (s[len] < '0' || s[len] > '9') {
			return 0;
		}
		len++;
		if (len > 10) {
			return 0;
		}
	}
	errno = 0;
	val = strtol(s, &endp, 10);
	if (errno != 0 || endp == s || *endp != '\0') {
		return 0;
	}
	return (val >= minVal && val <= maxVal);
}

int websIsValidMacAddr(const char *s)
{
	int i;

	if (s == NULL || strlen(s) != 17) {
		return 0;
	}
	for (i = 0; i < 17; i++) {
		if ((i % 3) == 2) {
			if (s[i] != ':') {
				return 0;
			}
		} else {
			char c = s[i];
			if (!((c >= '0' && c <= '9') ||
			      (c >= 'a' && c <= 'f') ||
			      (c >= 'A' && c <= 'F'))) {
				return 0;
			}
		}
	}
	return 1;
}

void websSyncShadowFromSysConf(void)
{
	char admPass[128];

	memset(admPass, 0, sizeof(admPass));
	MT_Get_Param(MTSECURITY_USER_PASSWD_VAR_NAME, admPass, sizeof(admPass) - 1);
	admPass[sizeof(admPass) - 1] = '\0';
	if (admPass[0] != '\0') {
		syncRootShadowPassword(admPass);
	}
}

static int syncConfPair(const char *jffsPath, const char *tmpPath,
	time_t *lastJM, off_t *lastJS, time_t *lastTM, off_t *lastTS)
{
	struct stat stJ, stT;
	int hasJ, hasT;
	int changed = 0;

	memset(&stJ, 0, sizeof(stJ));
	memset(&stT, 0, sizeof(stT));
	hasJ = (stat(jffsPath, &stJ) == 0);
	hasT = (stat(tmpPath, &stT) == 0);

	if (hasJ && (stJ.st_mtime != *lastJM || stJ.st_size != *lastJS)) {
		changed = 1;
	}
	if (hasT && (stT.st_mtime != *lastTM || stT.st_size != *lastTS)) {
		changed = 1;
	}
	if (!changed) {
		return 0;
	}

	if (hasJ && hasT) {
		if (stT.st_mtime > stJ.st_mtime) {
			loadConfigFromFile((char_t *)jffsPath);
			loadConfigFromFile((char_t *)tmpPath);
		} else {
			loadConfigFromFile((char_t *)tmpPath);
			loadConfigFromFile((char_t *)jffsPath);
		}
	} else if (hasJ) {
		loadConfigFromFile((char_t *)jffsPath);
	} else if (hasT) {
		loadConfigFromFile((char_t *)tmpPath);
	}

	*lastJM = hasJ ? stJ.st_mtime : 0;
	*lastJS = hasJ ? stJ.st_size : 0;
	*lastTM = hasT ? stT.st_mtime : 0;
	*lastTS = hasT ? stT.st_size : 0;
	return 1;
}

void websSyncConfigFromDiskIfChanged(void)
{
	static time_t sysJM = 0, sysTM = 0, wlJM = 0, wlTM = 0;
	static off_t sysJS = -1, sysTS = -1, wlJS = -1, wlTS = -1;
	int c1, c2;

	c1 = syncConfPair("/mnt/jffs2/sys.conf", "/tmp/sys.conf", &sysJM, &sysJS, &sysTM, &sysTS);
	c2 = syncConfPair("/mnt/jffs2/wlan0.conf", "/tmp/wlan0.conf", &wlJM, &wlJS, &wlTM, &wlTS);
	if (c1 || c2) {
		MT_ParseOnLoad();
		chmod("/tmp/web_env.tmp", 0600);
		if (c1) {
			websSyncShadowFromSysConf();
			websInitRealm();
		}
	}
}

void websGetParamOrDef(const char *key, const char *def,
	char *out, size_t outSize)
{
	if (out == NULL || outSize == 0) {
		return;
	}
	memset(out, 0, outSize);
	if (key != NULL) {
		MT_Get_Param((char *)key, out, outSize - 1);
		out[outSize - 1] = '\0';
	}
	if (out[0] == '\0' && def != NULL) {
		snprintf(out, outSize, "%s", def);
		out[outSize - 1] = '\0';
	}
}

void websReadKvFromFile(const char *path, const char *key, const char *def,
	char *out, size_t outSize)
{
	FILE *fp;
	char line[512];
	size_t keyLen;
	int found = 0;

	if (out == NULL || outSize == 0) {
		return;
	}
	out[0] = '\0';
	if (path != NULL && key != NULL) {
		keyLen = strlen(key);
		fp = fopen(path, "r");
		if (fp != NULL) {
			while (fgets(line, sizeof(line), fp) != NULL) {
				char *p = line;
				char *eq;
				while (*p == ' ' || *p == '\t') {
					p++;
				}
				if (strncmp(p, key, keyLen) == 0) {
					eq = p + keyLen;
					while (*eq == ' ' || *eq == '\t') {
						eq++;
					}
					if (*eq == '=') {
						char *val = eq + 1;
						size_t len;
						while (*val == ' ' || *val == '\t') {
							val++;
						}
						snprintf(out, outSize, "%s", val);
						out[outSize - 1] = '\0';
						len = strlen(out);
						while (len > 0 && (out[len - 1] == '\r' || out[len - 1] == '\n' ||
						                   out[len - 1] == ' ' || out[len - 1] == '\t')) {
							out[--len] = '\0';
						}
						found = 1;
					}
				}
			}
			fclose(fp);
		}
	}
	if ((!found || out[0] == '\0') && def != NULL) {
		snprintf(out, outSize, "%s", def);
		out[outSize - 1] = '\0';
	}
}

void websReadKvFromSysConf(const char *key, const char *def,
	char *out, size_t outSize)
{
	struct stat stT, stJ;
	int hasT, hasJ;
	const char *order[4];
	int nOrder = 0;
	int i;

	if (out == NULL || outSize == 0) {
		return;
	}
	out[0] = '\0';
	hasT = (stat("/tmp/sys.conf", &stT) == 0);
	hasJ = (stat("/mnt/jffs2/sys.conf", &stJ) == 0);
	if (hasT && (!hasJ || stT.st_mtime > stJ.st_mtime)) {
		order[nOrder++] = "/tmp/sys.conf";
		if (hasJ) order[nOrder++] = "/mnt/jffs2/sys.conf";
	} else {
		if (hasJ) order[nOrder++] = "/mnt/jffs2/sys.conf";
		if (hasT) order[nOrder++] = "/tmp/sys.conf";
	}
	order[nOrder++] = "/etc/sys.conf";
	order[nOrder++] = "/root/mtlk/etc/sys.conf";
	for (i = 0; i < nOrder; i++) {
		char tmp[256];
		websReadKvFromFile(order[i], key, "", tmp, sizeof(tmp));
		if (tmp[0] != '\0') {
			snprintf(out, outSize, "%s", tmp);
			out[outSize - 1] = '\0';
			return;
		}
	}
	if (def != NULL) {
		snprintf(out, outSize, "%s", def);
		out[outSize - 1] = '\0';
	}
}

int websReadFileTrimmed(const char *path, char *out, size_t outSize,
	int trimAllSpaces)
{
	FILE *fp;
	size_t n;

	if (out == NULL || outSize == 0) {
		return 0;
	}
	out[0] = '\0';
	if (path == NULL) {
		return 0;
	}
	fp = fopen(path, "r");
	if (fp == NULL) {
		return 0;
	}
	n = fread(out, 1, outSize - 1, fp);
	fclose(fp);
	out[n] = '\0';
	while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r' ||
	                 (trimAllSpaces && (out[n - 1] == ' ' || out[n - 1] == '\t')))) {
		out[--n] = '\0';
	}
	if (trimAllSpaces && out[0] != '\0') {
		char *p = out;
		while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
			p++;
		}
		if (p != out) {
			memmove(out, p, strlen(p) + 1);
		}
	}
	return (out[0] != '\0');
}

int websReadProcFirstLine(const char *path, char *out, size_t outSize)
{
	FILE *fp;
	char buf[128];
	char *p;
	size_t len;

	if (out == NULL || outSize == 0) {
		return 0;
	}
	out[0] = '\0';
	if (path == NULL) {
		return 0;
	}
	fp = fopen(path, "r");
	if (fp == NULL) {
		return 0;
	}
	if (fgets(buf, sizeof(buf), fp) != NULL) {
		p = buf;
		while (*p == ' ' || *p == '\t') {
			p++;
		}
		snprintf(out, outSize, "%s", p);
		out[outSize - 1] = '\0';
		len = strlen(out);
		while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r' ||
		                   out[len - 1] == ' ' || out[len - 1] == '\t')) {
			out[--len] = '\0';
		}
	}
	fclose(fp);
	return (out[0] != '\0');
}

int websCountFileLines(const char *path)
{
	FILE *fp;
	char line[256];
	int count = 0;

	fp = fopen(path, "r");
	if (fp == NULL) {
		return 0;
	}
	while (fgets(line, sizeof(line), fp) != NULL) {
		size_t len = strlen(line);
		if (len > 0 && line[len - 1] == '\n') {
			count++;
		}
	}
	fclose(fp);
	return count;
}

int websIsPidFileAlive(const char *path)
{
	FILE *fp;
	char buf[32];
	long pid = 0;

	fp = fopen(path, "r");
	if (fp == NULL) {
		return 0;
	}
	memset(buf, 0, sizeof(buf));
	if (fgets(buf, sizeof(buf) - 1, fp) != NULL) {
		char *p = buf;
		while (*p >= '0' && *p <= '9') {
			if (pid > 100000L) {
				pid = 0;
				break;
			}
			pid = pid * 10L + (*p - '0');
			p++;
		}
		if (*p != '\0' && *p != '\n' && *p != '\r' && *p != ' ' && *p != '\t') {
			pid = 0;
		}
	}
	fclose(fp);
	if (pid <= 1L || pid > 1000000L) {
		return 0;
	}
	return (kill((pid_t)pid, 0) == 0) ? 1 : 0;
}
