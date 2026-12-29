/*
 * wap610n_internal.h -- Shared internal declarations for WAP610N GoAhead modules
 *
 * Strict C89 / GNU89 header for GCC 3.4.6 ARM uClibc.
 */

#ifndef WAP610N_INTERNAL_H
#define WAP610N_INTERNAL_H

#include "../uemf.h"
#include "../wsIntrn.h"
#include <stddef.h>
#include <time.h>

/* Global process-busy state (sysconf_util.c) */
extern int waitOtherProcess;
extern time_t waitOtherProcessSince;

/* Monotonic apply-lock & process helpers (sysconf_util.c) */
long websReadMonotonicSec(void);
void websCloseInheritedFds(void);
int isWaitOtherProcessBusy(void);
void setWaitOtherProcess(int busy);

/* Form variable & WEP key helpers (sysconf_util.c) */
void websCopyFormVar(webs_t wp, char_t *name, char *dst, size_t dstSize);
int websIsAllHexDigits(const char *s);
void websFormatWepKeyParam(const char *inKey, char *outKey, size_t outSize);

/* Input validation helpers (sysconf_util.c) */
int websIsSafeConfigText(const char *s, size_t maxLen);
int websIsValidIdentStr(const char *s, size_t minLen, size_t maxLen);
int websIsValidHostName(const char *s);
int websIsValidIpv4(const char *s);
int websIsValidDigitsRange(const char *s, long minVal, long maxVal);
int websIsValidMacAddr(const char *s);

/* Config file, KV, procfs, and PID helpers (sysconf_util.c) */
int websReadConfValueExact(const char *path, const char *key,
	char *out, size_t outSize);
void websPreserveCustomSysConfKeys(void);
void websSyncShadowFromSysConf(void);
void websSyncConfigFromDiskIfChanged(void);
void websGetParamOrDef(const char *key, const char *def,
	char *out, size_t outSize);
void websReadKvFromFile(const char *path, const char *key, const char *def,
	char *out, size_t outSize);
void websReadKvFromSysConf(const char *key, const char *def,
	char *out, size_t outSize);
int websReadFileTrimmed(const char *path, char *out, size_t outSize,
	int trimAllSpaces);
int websReadProcFirstLine(const char *path, char *out, size_t outSize);
int websCountFileLines(const char *path);
int websIsPidFileAlive(const char *path);

/* Live wireless ioctl & JSON API handlers (api_json.c) */
void websReadLiveWlanIoctl(char *essidOut, size_t essidSz,
	char *chOut, size_t chSz, char *bandOut, size_t bandSz,
	char *bssidOut, size_t bssidSz);
int websApiHandler(webs_t wp, char_t *urlPrefix, char_t *webDir,
	int arg, char_t *url, char_t *path, char_t *query);

/* Safe non-blocking ASP & Form handlers (net_forms.c) */
int safeAspWaitToRedirect(int eid, webs_t wp, int argc, char_t **argv);
int safeAspGetWirelessChannel(int eid, webs_t wp, int argc, char_t **argv);
int safeAspGetBSSID(int eid, webs_t wp, int argc, char_t **argv);
int safeAspGetParamJs(int eid, webs_t wp, int argc, char_t **argv);
void safeFormNetworkBasic(webs_t wp, char_t *path, char_t *query);
void safeFormWirelessBasic(webs_t wp, char_t *path, char_t *query);
void safeFormWirelessTypeSet(webs_t wp, char_t *path, char_t *query);

/* External GoAhead / WAP610N symbols provided by other WebServer objects */
extern void defaultErrorHandler(int etype, char_t *msg);
extern void defaultTraceHandler(int level, char_t *buf);
extern void upldForm(webs_t wp, char_t *path, char_t *query);
extern void formDumpFirmware(webs_t wp, char_t *path, char_t *query);
extern int getWLSBridgePort(void);
extern int websCgiHasActive(void);

#endif /* WAP610N_INTERNAL_H */
