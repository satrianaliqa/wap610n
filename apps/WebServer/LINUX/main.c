/*
 * main.c -- Main program for the GoAhead WebServer (LINUX version)
 *
 * Copyright (c) GoAhead Software Inc., 1995-2000. All Rights Reserved.
 *
 * See the file "license.txt" for usage and redistribution license requirements
 *
 * $Id: main.c,v 1.5 2003/09/11 14:03:46 bporter Exp $
 */

/******************************** Description *********************************/

/*
 *	Main program for the GoAhead WebServer. Initializes and configures the
 *	HTTP server, signal handling, route registration, and main event loop.
 */

/********************************* Includes ***********************************/

#include	"wap610n_internal.h"
#include	<stdarg.h>
#include	<signal.h>
#include	<unistd.h>
#include	<sys/types.h>
#include	<sys/wait.h>
#include	<fcntl.h>
#include	<sys/stat.h>
#include	<sys/ipc.h>
#include	<sys/msg.h>
#include	"../mt_validation.h"
#include	"../mt_task.h"
#include	"../wireless.h"
#include	"../wps.h"
#include	"../management.h"
#include	"../utils.h"

#ifdef WEBS_SSL_SUPPORT
#include	"../websSSL.h"
#endif

#ifdef USER_MANAGEMENT_SUPPORT
#include	"../um.h"
void	formDefineUserMgmt(void);
#endif

#include	"../hnap_interfaces.h" /* Add for HNAP support - Ricky Cao */
#include	"../device_discover.h" /* Add for treat broadcast device discover packet - Ricky Cao */

#define FIREWALL_RELOAD_KEY	9999

/*********************************** Locals ***********************************/

static char_t		*rootWeb = T("web");	/* Root web directory */
static char_t		*password = T("");		/* Security password */
static int			retries = 5;			/* Server port retries */
static int			finished;				/* Finished flag */
static volatile sig_atomic_t ReParseOnLoad = 0;

int websMainPid = 0;

/****************************** Forward Declarations **************************/

static int	initWebs(void);
static int	websHomePageHandler(webs_t wp, char_t *urlPrefix, char_t *webDir,
				int arg, char_t *url, char_t *path, char_t *query);
#ifdef B_STATS
static void	printMemStats(int handle, char_t *fmt, ...);
static void	memLeaks(void);
#endif

/*********************************** Helpers **********************************/

static void websDiag(const char *message)
{
	int fd;

	fd = open("/dev/kmsg", O_WRONLY | O_NONBLOCK);
	if (fd >= 0) {
		write(fd, "<4>wap610n-webs: ",
			sizeof("<4>wap610n-webs: ") - 1);
		write(fd, message, strlen(message));
		write(fd, "\n", 1);
		close(fd);
	}
	printf("wap610n-webs: %s\n", message);
}

/*
 * Wrap vfork() used by precompiled proprietary object blobs (e.g. wireless.o).
 * On uClibc/Linux, vfork() suspends the parent thread and shares address space,
 * which freezes GoAhead HTTP serving, corrupts heap via lang_free(), and leaks
 * open HTTP sockets into background daemons. Replace with fork() + FD close.
 */
pid_t __wrap_vfork(void)
{
	return fork();
}

void CatchSIG(int s)
{
	(void)s;
	ReParseOnLoad = 1;
}

/*********************************** Code *************************************/

/*
 *	Main -- entry point from LINUX
 */

int main(int argc, char **argv)
{
	struct sigaction setup_action;
	sigset_t block_mask;
	int firewallReloadID;
	struct msgbuffer {
		long mtype;
		char mtext[1025];
	} msgInfo;

	websMainPid = (int)getpid();
	/* Prevent mt_api.o temp files (e.g. /tmp/web_env.tmp) from being world-readable */
	umask(0077);
	websDiag("startup");

	firewallReloadID = msgget(FIREWALL_RELOAD_KEY, IPC_CREAT | 0600);
	if (firewallReloadID == -1) {
		printf("goahead: Create firewall reload message queue fail!\n");
		perror("msgget");
	}

	if (!MT_ParseArguments(argc, argv)) {
		websDiag("argument parsing failed");
		return MT_ShowHelp();
	}

	sigemptyset(&block_mask);
	sigaddset(&block_mask, SIGHUP);
	setup_action.sa_handler = CatchSIG;
	setup_action.sa_mask = block_mask;
	setup_action.sa_flags = 0;
	sigaction(SIGHUP, &setup_action, NULL);

/*
 *	Initialize the memory allocator. Allow use of malloc and start
 *	with a 60K heap.  For each page request approx 8KB is allocated.
 *	60KB allows for several concurrent page requests.  If more space
 *	is required, malloc will be used for the overflow.
 */
	bopen(NULL, (60 * 1024), B_USE_MALLOC);
	signal(SIGPIPE, SIG_IGN);
	signal(SIGCHLD, SIG_IGN);

/*
 *	Initialize the web server
 */
	if (initWebs() < 0) {
		websDiag("web server initialization failed");
		printf("Failed to initialize web server. Aborting.\n");
		return -1;
	}

#ifdef WEBS_SSL_SUPPORT
	websSSLOpen();
#endif

	device_discover_open(); /* Discover device on different subnet for Linksys Direct TV */

	if (!MT_Read_All_Params()) {
		websDiag("configuration parameters could not be loaded");
		printf("Cannot read parameters. Aborting.\n");
		return -1;
	}
	chmod("/tmp/web_env.tmp", 0600);
	websSyncShadowFromSysConf();

	websInitRealm(); /* Add for WET610N - Ricky Cao on 2008/09/03 */

/*
 *	Basic event loop. SocketReady returns true when a socket is ready for
 *	service. SocketSelect will block until an event occurs. SocketProcess
 *	will actually do the servicing.
 */
	if (lang_init())
		printf("goahead.c: multi-lang init success.\n");
	else
		printf("goahead.c: multi-lang init fail.\n");

	while (!finished) {
		if (websMainPid > 0 && (int)getpid() != websMainPid) {
			/* Guard against leaked forked child ever entering main event loop */
			_exit(0);
		}
		if (socketReady(-1) || socketSelect(-1, websCgiHasActive() ? 25 : 1000)) {
			socketProcess(-1);
		}
		websCgiCleanup();
		emfSchedProcess();

		/* Check IPC message queue for debug toggle */
		if (firewallReloadID != -1) {
			int mlen = msgrcv(firewallReloadID, &msgInfo, (size_t)(sizeof(msgInfo.mtext) - 1), 0, IPC_NOWAIT | MSG_NOERROR);
			if (mlen >= 0) {
				msgInfo.mtext[mlen] = '\0';
				printf("goahead: Get message from send_event, the message is %s\n", msgInfo.mtext);
				if (!strcmp(msgInfo.mtext, "openDebug")) {
					printf("goahead: Open Debug message.\n");
					openDebug = 1;
				} else if (!strcmp(msgInfo.mtext, "closeDebug")) {
					printf("goahead: Close Debug message.\n");
					openDebug = 0;
				}
			}
		}
		if (ReParseOnLoad == 1) {
			ReParseOnLoad = 0;
			debug_printf("CatchSIG: Reload flash content in the Web Server.\n");
			websSyncConfigFromDiskIfChanged();
			loadConfigFromFile("/mnt/jffs2/wlan0.conf");
			loadConfigFromFile("/mnt/jffs2/sys.conf");
			if (access("/tmp/sys.conf", R_OK) == 0) {
				loadConfigFromFile("/tmp/sys.conf");
			}
			MT_ParseOnLoad();
			chmod("/tmp/web_env.tmp", 0600);
			websSyncShadowFromSysConf();
			websInitRealm();
			lang_free();
			lang_init();
			setWaitOtherProcess(0);
		}
	}

#ifdef WEBS_SSL_SUPPORT
	websSSLClose();
#endif

#ifdef USER_MANAGEMENT_SUPPORT
	umClose();
#endif

/*
 *	Close the socket module, report memory leaks and close the memory allocator
 */
	websCloseServer();
	socketClose();
	MT_Free_Params();
#ifdef B_STATS
	memLeaks();
#endif
	bclose();
	return 0;
}

/******************************************************************************/
/*
 *	Initialize the web server.
 */

static int initWebs(void)
{
	struct in_addr	intaddr = {0};
	char			host[128] = "localhost", dir[128], webdir[128];
	char			*cp;
	char_t			wbuf[128];

/*
 *	Initialize the socket subsystem
 */
	socketOpen();

#ifdef USER_MANAGEMENT_SUPPORT
/*
 *	Initialize the User Management database
 */
	umOpen();
	umRestore(T("umconfig.txt"));
#endif

/*
 *	Set ../web as the root web. Modify this to suit your needs
 */
	if (getcwd(dir, sizeof(dir)) == NULL) {
		strncpy(dir, "/root/mtlk", sizeof(dir) - 1);
		dir[sizeof(dir) - 1] = '\0';
	} else if ((cp = strrchr(dir, '/'))) {
		*cp = '\0';
	}
	snprintf(webdir, sizeof(webdir), "%s/%s", dir, rootWeb);
	webdir[sizeof(webdir) - 1] = '\0';

	websSetDefaultDir(webdir);

/*
 *	Configure the web server options before opening the web server
 */
	websSetDefaultDir(MT_WebRootDir);
	cp = inet_ntoa(intaddr);
	ascToUni(wbuf, cp, min(strlen(cp) + 1, sizeof(wbuf)));
	websSetIpaddr(wbuf);
	ascToUni(wbuf, host, min(strlen(host) + 1, sizeof(wbuf)));
	websSetHost(wbuf);

	websSetDefaultPage(T("index.html"));
	websSetPassword(password);

/*
 *	Open the web server on the given port. If that port is taken, try
 *	the next sequential port for up to "retries" attempts.
 */
	if (websOpenServer(websPort, retries) < 0) {
		websDiag("HTTP listen socket could not be opened");
		printf("Failed to open HTTP listen socket.\n");
		return -1;
	}
	websDiag("HTTP listener initialized");

/*
 *	First create the URL handlers. Note: handlers are called in sorted order
 *	with the longest path handler examined first. Here we define the security
 *	handler, forms handler and the default web page handler.
 */
	websUrlHandlerDefine(T(""), NULL, 0, websSecurityHandler,
		WEBS_HANDLER_FIRST);
	websUrlHandlerDefine(T("/goform"), NULL, 0, websFormHandler, 0);
	websUrlHandlerDefine(T("/cgi-bin"), NULL, 0, websCgiHandler, 0);
	/* /virtualtmp removed: never expose /tmp (sys.conf, wlan0.conf, etc.) over HTTP */

#ifdef MT_USE_STAT_TASK
	websUrlHandlerDefine(T("/mt_stat"), NULL, 0, websStatisticsHandler, 0);
#endif
	websUrlHandlerDefine(T("/HNAP1"), NULL, 0, websHNAPHandler, 0);
	websUrlHandlerDefine(T("/api"), NULL, 0, websApiHandler, 0);
	websUrlHandlerDefine(T(""), NULL, 0, websDefaultHandler,
		WEBS_HANDLER_LAST);

	/* Define all ASP functions and CGI forms */
	MT_DefineAPIFuncs();
	MT_DefineValidationFuncs();

	/* Define U-Media API & safe non-blocking overrides */
	formDefineWireless();
	formDefineManagement();
	formDefineUtils();
	formDefineWPS();
	websFormDefine(T("dumpFirmware"), formDumpFirmware);
	websFormDefine(T("wirelessTypeSet"), safeFormWirelessTypeSet);
	websFormDefine(T("networkBasic"), safeFormNetworkBasic);
	websFormDefine(T("wirelessBasic"), safeFormWirelessBasic);
	websAspDefine(T("waitToRedirect"), safeAspWaitToRedirect);
	websAspDefine(T("getWirelessChannel"), safeAspGetWirelessChannel);
	websAspDefine(T("getBSSID"), safeAspGetBSSID);
	websAspDefine(T("getParamJs"), safeAspGetParamJs);

/*
 *	Create the Form handlers for the User Management pages
 */
#ifdef USER_MANAGEMENT_SUPPORT
	formDefineUserMgmt();
#endif

/*
 *	Create a handler for the default home page
 */
	websUrlHandlerDefine(T("/"), NULL, 0, websHomePageHandler, 0);
	return 0;
}

/******************************************************************************/
/*
 *	Home page handler
 */

static int isSafeLocalRedirectPath(const char *target)
{
	const unsigned char *p;

	if (target == NULL || target[0] != '/') {
		return 0;
	}
	if (target[1] == '/' || target[1] == '\\') {
		return 0;
	}
	for (p = (const unsigned char *)target; *p != '\0'; p++) {
		if (*p < 0x20 || *p == 0x7f || *p == '\\' ||
		    *p == '\"' || *p == '<' || *p == '>') {
			return 0;
		}
	}
	return 1;
}

static void sendUiModeRedirect(webs_t wp, const char *target, const char *mode)
{
	const char *safeTarget = isSafeLocalRedirectPath(target) ? target : "/network/ap_network.asp";

	wp->flags &= ~WEBS_KEEP_ALIVE;
	websWrite(wp, T("HTTP/1.0 302 Redirect\r\n"));
	websWrite(wp, T("Server: %s\r\n"), WEBS_NAME);
	websWrite(wp, T("Location: %s\r\n"), (char_t *)safeTarget);
	websWrite(wp, T("Set-Cookie: ui=%s; Path=/\r\n"), (char_t *)mode);
	websWrite(wp, T("Pragma: no-cache\r\n"));
	websWrite(wp, T("Cache-Control: no-store\r\n"));
	websWrite(wp, T("Connection: close\r\n\r\n"));
	websDone(wp, 302);
}

static int websHomePageHandler(webs_t wp, char_t *urlPrefix, char_t *webDir,
	int arg, char_t *url, char_t *path, char_t *query)
{
	static const struct {
		const char *aspPath;
		const char *target;
	} legacyMap[] = {
		{ "/default.asp", "/index.html" },
		{ "/index.asp", "/index.html" },
		{ "/network/ap_network.asp", "/index.html#network" },
		{ "/network/sta_network.asp", "/index.html#network" },
		{ "/wireless/security.asp", "/index.html#wireless" },
		{ "/wireless/wireless_basic.asp", "/index.html#wireless" },
		{ "/wireless/wireless_advanced.asp", "/index.html#wireless" },
		{ "/wireless/wmm.asp", "/index.html#wireless" },
		{ "/wireless/wps_status.asp", "/index.html#wireless" },
		{ "/station/wireless_basic.asp", "/index.html#wireless" },
		{ "/station/wireless_advanced.asp", "/index.html#wireless" },
		{ "/station/wmm.asp", "/index.html#wireless" },
		{ "/station/wps_status.asp", "/index.html#wireless" },
		{ "/wireless/site_survey.asp", "/index.html#survey" },
		{ "/station/site_survey.asp", "/index.html#survey" },
		{ "/admin/management.asp", "/index.html#system" },
		{ "/admin/upgrade.asp", "/index.html#system" },
		{ "/admin/factory_defaults.asp", "/index.html#system" },
		{ "/status/device_status.asp", "/index.html#status" },
		{ "/status/sta_link_status.asp", "/index.html#status" },
		{ "/status/about.asp", "/index.html#status" }
	};
	size_t i;
	int isClassic = 0;

	(void)urlPrefix;
	(void)webDir;
	(void)arg;
	(void)url;

	websSyncConfigFromDiskIfChanged();

	if (query != NULL && strstr(query, "modern=1") != NULL) {
		sendUiModeRedirect(wp, "/index.html", "modern");
		return 1;
	}
	if (query != NULL && strstr(query, "classic=1") != NULL) {
		const char *dest = "/network/ap_network.asp";
		if (path != NULL && *path != '\0' && strcmp(path, "/") != 0 &&
		    strcmp(path, "/index.html") != 0 && strcmp(path, "/default.asp") != 0 &&
		    strcmp(path, "/index.asp") != 0) {
			dest = path;
		}
		sendUiModeRedirect(wp, dest, "classic");
		return 1;
	}
	if (wp != NULL && wp->cookie != NULL && strstr(wp->cookie, "ui=classic") != NULL) {
		isClassic = 1;
	}

	if (path == NULL || *path == '\0' || strcmp(path, "/") == 0) {
		websRedirect(wp, isClassic ? T("/network/ap_network.asp") : T("/index.html"));
		return 1;
	}
	if (isClassic) {
		return 0;
	}
	for (i = 0; i < sizeof(legacyMap) / sizeof(legacyMap[0]); i++) {
		if (strcmp(path, legacyMap[i].aspPath) == 0) {
			websRedirect(wp, (char_t *)legacyMap[i].target);
			return 1;
		}
	}
	return 0;
}

/******************************************************************************/
/*
 *	Default error handler.  The developer should insert code to handle
 *	error messages in the desired manner.
 */

void defaultErrorHandler(int etype, char_t *msg)
{
	(void)etype;
	(void)msg;
#if 0
	write(1, msg, gstrlen(msg));
#endif
}

/******************************************************************************/
/*
 *	Trace log. Customize this function to log trace output
 */

void defaultTraceHandler(int level, char_t *buf)
{
	(void)level;
	(void)buf;
/*
 *	The following code would write all trace regardless of level
 *	to stdout.
 */
#if 0
	if (buf) {
		write(1, buf, gstrlen(buf));
	}
#endif
}

/******************************************************************************/
/*
 *	Returns a pointer to an allocated qualified unique temporary file name.
 *	This filename must eventually be deleted with bfree();
 */

char_t *websGetCgiCommName(void)
{
	char_t	tmpl[64];
	int		tfd;

	snprintf(tmpl, sizeof(tmpl), "/tmp/cgi_XXXXXX");
	tmpl[sizeof(tmpl) - 1] = '\0';
	tfd = mkstemp(tmpl);
	if (tfd >= 0) {
		close(tfd);
		return bstrdup(B_L, tmpl);
	}
	return bstrdup(B_L, T("/tmp/cgi_fallback"));
}

/******************************************************************************/
/*
 *	Launch the CGI process and return a handle to it.
 */

int websLaunchCgiProc(char_t *cgiPath, char_t **argp, char_t **envp,
					  char_t *stdIn, char_t *stdOut)
{
	int	pid, fdin, fdout, rc;
	struct stat stIn, stOut;
	const char errMsg[] = "content-type: text/html\n\nExecution of cgi process failed\n";

#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif

	debug_printf("websLaunchCgiProc: Into websLaunchCgiProc pid=%d\n", getpid());

	fdin = fdout = rc = -1;
	if ((fdin = open(stdIn, O_RDONLY | O_NOFOLLOW)) < 0 ||
		(fdout = open(stdOut, O_WRONLY | O_TRUNC | O_NOFOLLOW)) < 0 ||
		fstat(fdin, &stIn) != 0 || !S_ISREG(stIn.st_mode) ||
		fstat(fdout, &stOut) != 0 || !S_ISREG(stOut.st_mode)) {
		if (fdin >= 0) {
			close(fdin);
		}
		if (fdout >= 0) {
			close(fdout);
		}
		return -1;
	}
	fcntl(fdin, F_SETFD, FD_CLOEXEC);
	fcntl(fdout, F_SETFD, FD_CLOEXEC);

	rc = pid = fork();
	if (pid == 0) {
		/* Child process: restore default signals, redirect stdio, close inherited FDs */
		int tmpOut = fdout;
		if (tmpOut == 0) {
			tmpOut = dup(fdout);
			if (tmpOut < 0) {
				_exit(127);
			}
		}
		if (dup2(fdin, 0) == -1 || dup2(tmpOut, 1) == -1) {
			_exit(127);
		}
		websCloseInheritedFds();
		gchdir(MT_WebRootDir);

		execve(cgiPath, argp, envp);
		write(1, errMsg, sizeof(errMsg) - 1);
		_exit(127);
	}

	close(fdout);
	close(fdin);
	return rc;
}

/******************************************************************************/
/*
 *	Check the CGI process.  Return 0 if it does not exist; non 0 if it does.
 */

int websCheckCgiProc(int handle)
{
	int rc;
/*
 *	Check to see if the CGI child process has terminated or not yet.
 *	When SIGCHLD is SIG_IGN, waitpid returns -1 with errno == ECHILD when the child exits.
 */
	rc = waitpid(handle, NULL, WNOHANG);
	if (rc == -1 && errno == EINTR) {
		return 1;
	}
	if (rc == handle || rc == -1) {
		return 0;
	} else {
		return 1;
	}
}

/******************************************************************************/

#ifdef B_STATS
static void memLeaks(void)
{
	int		fd;

	if ((fd = gopen(T("leak.txt"), O_CREAT | O_TRUNC | O_WRONLY, 0666)) >= 0) {
		bstats(fd, printMemStats);
		close(fd);
	}
}

/******************************************************************************/
/*
 *	Print memory usage / leaks
 */

static void printMemStats(int handle, char_t *fmt, ...)
{
	va_list		args;
	char_t		buf[256];

	va_start(args, fmt);
	vsprintf(buf, fmt, args);
	va_end(args);
	write(handle, buf, strlen(buf));
}
#endif

/******************************************************************************/
