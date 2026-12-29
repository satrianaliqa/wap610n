/*
 * webs.c -- GoAhead Embedded HTTP webs server
 *
 * Copyright (c) GoAhead Software Inc., 1995-2000. All Rights Reserved.
 *
 * See the file "license.txt" for usage and redistribution license requirements
 *
 * $Id: webs.c,v 1.16 2003/04/11 18:02:02 bporter Exp $
 */

/******************************** Description *********************************/

/*
 *	This module implements an embedded HTTP/1.1 web server. It supports
 *	loadable URL handlers that define the nature of URL processing performed.
 */

/********************************* Includes ***********************************/

#include	"wsIntrn.h"
#ifdef DIGEST_ACCESS_SUPPORT
	#include	"websda.h"
#endif
#include	"mt_api.h"

#define  MAX_LINE 1024
#define  CTYPE_MULTIPART		T("multipart/form-data")
#define  BOUNDARY_KWD           "boundary="

/******************************** Global Data *********************************/

websStatsType	websStats;				/* Web access stats */
webs_t			*webs;					/* Open connection list head */
sym_fd_t		websMime;				/* Set of mime types */
int				websMax;				/* List size */
int				websPort;				/* Listen port for server */
char_t			websHost[64];			/* Host name for the server */
char_t			websIpaddr[64];			/* IP address for the server */
char_t			*websHostUrl = NULL;	/* URL to access server */
char_t			*websIpaddrUrl = NULL;	/* URL to access server */
int				updateLinkStatusTag = 0;
int				wpsArrayIndex = 0;
int				wpsErrorCount = 0;
int				wpsStatusArray[wpsArraySize];

/*********************************** Locals ***********************************/
/*
 *	Standard HTTP error codes
 */

websErrorType websErrors[] = {
	{ 200, T("Data follows") },
	{ 204, T("No Content") },
	{ 301, T("Redirect") },
	{ 302, T("Redirect") },
	{ 304, T("Use local copy") },
	{ 400, T("Page not found") },
	{ 401, T("Unauthorized") },
	{ 403, T("Forbidden") },
	{ 404, T("Site or Page Not Found") },
	{ 405, T("Access Denied") },
	{ 500, T("Web Error") },
	{ 501, T("Not Implemented") },
	{ 503, T("Site Temporarily Unavailable. Try again.") },
	{ 0, NULL }
};

#ifdef WEBS_LOG_SUPPORT
static char_t	websLogname[64] = T("log.txt");	/* Log filename */
static int 		websLogFd;						/* Log file handle */
#endif

static int		websListenSock;					/* Listen socket */
static char_t	websRealm[64] = T("GoAhead");	/* Realm name */

static int		websOpenCount = 0;		/* count of apps using this module */

/**************************** Forward Declarations ****************************/


/*static char_t 	*websErrorMsg(int code);*/
static int 		websGetInput(webs_t wp, char_t **ptext, int *nbytes);
static int 		websParseFirst(webs_t wp, char_t *text);
static void 	websParseRequest(webs_t wp);
static void		websSocketEvent(int sid, int mask, int data);
static int		websGetTimeSinceMark(webs_t wp);
static void	 extractUploadedFileContent(webs_t wp);
static char_t	*websSafeUrl(const char_t *url);
extern int		websCheckSameOrigin(webs_t wp);

#ifdef WEBS_LOG_SUPPORT
static void 	websLog(webs_t wp, int code);
#endif
#ifdef WEBS_IF_MODIFIED_SUPPORT
static time_t	dateParse(time_t tip, char_t *cmd);
#endif

/*********************************** Code *************************************/

//Tom.Hung 2009-7-21, getFlashSize from /proc/mtd
int getFlashSize(void)
{
	unsigned int flash_size;
	FILE *fp;
	char line[128];

	fp = fopen("/proc/mtd", "r");
	if (fp == NULL)
		return -1;

	while (fgets(line, sizeof(line), fp) != NULL)
	{
		if (sscanf(line, "mtd0: %x", &flash_size) == 1)
		{
			fclose(fp);
			if (flash_size >= 0x400000)
				return KERNEL_MTD_PARTITION_SIZE;
			if (flash_size >= 0x200000)
				return 0x1b0000;
			return -1;
		}
	}

	fclose(fp);
	return -1;
}
//Tom.Hung 2009-7-21

static int websLoadAdminPass(char_t *outPass, size_t outSize)
{
	static const char *confPaths[2] = { "/mnt/jffs2/sys.conf", "/tmp/sys.conf" };
	FILE *fp;
	char line[256];
	int idx;
	int found = 0;

	if (outPass == NULL || outSize < 2) {
		return 0;
	}
	outPass[0] = '\0';
	if (MT_Get_Param(MTSECURITY_USER_PASSWD_VAR_NAME, outPass, (int)(outSize - 1)) > 0) {
		outPass[outSize - 1] = '\0';
		if (outPass[0] != '\0') {
			return 1;
		}
	}
	for (idx = 0; idx < 2; idx++) {
		fp = fopen(confPaths[idx], "r");
		if (fp == NULL) {
			continue;
		}
		found = 0;
		while (fgets(line, sizeof(line), fp) != NULL) {
			char *p = line;
			size_t klen = 0;
			char *eq;
			char *val;
			char *end;

			while (*p == ' ' || *p == '\t') p++;
			if (*p == '^') p++;
			if (strncmp(p, "AdminPassword", 13) == 0 &&
				(p[13] == '=' || p[13] == ' ' || p[13] == '\t')) {
				klen = 13;
			} else if (strncmp(p, "Password", 8) == 0 &&
				(p[8] == '=' || p[8] == ' ' || p[8] == '\t')) {
				klen = 8;
			} else {
				continue;
			}
			eq = strchr(p + klen, '=');
			if (eq == NULL) {
				continue;
			}
			val = eq + 1;
			while (*val == ' ' || *val == '\t') val++;
			end = strpbrk(val, "\r\n");
			if (end != NULL) {
				*end = '\0';
			}
			end = val + strlen(val);
			while (end > val && (end[-1] == ' ' || end[-1] == '\t')) {
				end--;
				*end = '\0';
			}
			if (val[0] != '\0') {
				strncpy(outPass, val, outSize - 1);
				outPass[outSize - 1] = '\0';
				found = 1;
			}
		}
		fclose(fp);
		if (found) {
			return 1;
		}
	}
	return 0;
}

static void websDropKernelCaches(void)
{
	FILE *fp = fopen("/proc/sys/vm/drop_caches", "w");
	if (fp != NULL) {
		fputs("3\n", fp);
		fclose(fp);
	}
}

static int websVerifyUploadAuth(webs_t wp)
{
	extern int isIPFromWLS(const char *ip);
	char_t adminUser[MT_MAX_PARAM_VALUE_LENGTH];
	char_t adminPass[MT_MAX_PARAM_VALUE_LENGTH];
	char wirelessMgmt[16];

	if (wp == NULL) {
		return 0;
	}
	memset(wirelessMgmt, 0, sizeof(wirelessMgmt));
	MT_Get_Param("WirelessMgmtEnabled", wirelessMgmt, sizeof(wirelessMgmt) - 1);
	wirelessMgmt[sizeof(wirelessMgmt) - 1] = '\0';
	if (strcmp(wirelessMgmt, "0") == 0 && isIPFromWLS(wp->ipaddr)) {
		return 0;
	}
	if (!websLoadAdminPass(adminPass, sizeof(adminPass))) {
		return 0;
	}
	memset(adminUser, 0, sizeof(adminUser));
	MT_Get_Param(MTSECURITY_USER_NAME_VAR_NAME, adminUser, sizeof(adminUser) - 1);
	adminUser[sizeof(adminUser) - 1] = '\0';
	if (wp->flags & WEBS_AUTH_BASIC) {
		if (wp->password == NULL || wp->password[0] == '\0') {
			return 0;
		}
		if (adminUser[0] != '\0' && (wp->userName == NULL || strcmp(wp->userName, adminUser) != 0)) {
			return 0;
		}
		return (strcmp(wp->password, adminPass) == 0) ? 1 : 0;
	}
	return 0;
}

/* Add for WET610N - Ricky Cao on 2008/09/03 */
/* Use device name to instead of the original realm */
void websInitRealm(void)
{
	char DeviceName[MT_MAX_PARAM_VALUE_LENGTH];
	memset(DeviceName, 0, sizeof(DeviceName));
	MT_Get_Param("HostName", DeviceName, sizeof(DeviceName) - 1);
	DeviceName[sizeof(DeviceName) - 1] = '\0';
	printf("DeviceName for realm = %s (len = %d)\n", DeviceName, (int)strlen(DeviceName));
	if(strcmp(DeviceName, websRealm)){
		if(strlen(DeviceName)>=64){
			strcpy(websRealm, "GoAhead");
		}else{
			memset(websRealm, 0, 64);
			memcpy(websRealm, DeviceName, strlen(DeviceName));
		}
	}
}

/*
 *	Open the GoAhead WebServer
 */

int websOpenServer(int port, int retries)
{
	websMimeType	*mt;

	if (++websOpenCount != 1) {
		return websPort;
	}

	a_assert(port > 0);
	a_assert(retries >= 0);

#ifdef WEBS_PAGE_ROM
	websRomOpen();
#endif

	webs = NULL;
	websMax = 0;
/*
 *	Create a mime type lookup table for quickly determining the content type
 */
	websMime = symOpen(WEBS_SYM_INIT_4099);
	a_assert(websMime >= 0);
	for (mt = websMimeList; mt->type; mt++) {
		symEnter(websMime, mt->ext, valueString(mt->type, 0), 0);
	}

/*
 *	Open the URL handler module. The caller should create the required
 *	URL handlers after calling this function.
 */
	if (websUrlHandlerOpen() < 0) {
		return -1;
	}
	websFormOpen();

#ifdef WEBS_LOG_SUPPORT
/*
 *	Optional request log support
 */
	websLogFd = gopen(websLogname, O_CREAT | O_TRUNC | O_APPEND | O_WRONLY, 
		0666);
	a_assert(websLogFd >= 0);
#endif
	
	return websOpenListen(port, retries);
}

/******************************************************************************/
/*
 *	Close the GoAhead WebServer
 */

void websCloseServer()
{
	webs_t	wp;
	int		wid;

	if (--websOpenCount > 0) {
		return;
	}

/*
 *	Close the listen handle first then all open connections.
 */
	websCloseListen();

/* 
 *	Close each open browser connection and free all resources
 */
	for (wid = websMax - 1; webs && wid >= 0; wid--) {
		if ((wp = webs[wid]) == NULL) {
			continue;
		}
		socketCloseConnection(wp->sid);
		websFree(wp);
	}

#ifdef WEBS_LOG_SUPPORT
	if (websLogFd >= 0) {
		close(websLogFd);
		websLogFd = -1;
	}
#endif

#ifdef WEBS_PAGE_ROM
	websRomClose();
#endif
	symClose(websMime);
	websFormClose();
	websUrlHandlerClose();
}

/******************************************************************************/
/*
 *	Open the GoAhead WebServer listen port
 */

int websOpenListen(int port, int retries)
{
	int		i, orig;

	a_assert(port > 0);
	a_assert(retries >= 0);

	orig = port;
/*
 *	Open the webs webs listen port. If we fail, try the next port.
 */
	for (i = 0; i <= retries; i++) {
		websListenSock = socketOpenConnection(NULL, port, websAccept, 0);
		if (websListenSock >= 0) {
#ifndef __NO_FCNTL
			{
				int rawFd = socketGetHandle(websListenSock);
				if (rawFd >= 0) {
					fcntl(rawFd, F_SETFD, FD_CLOEXEC);
				}
			}
#endif
			break;
		}
		port++;
	}
	if (i > retries) {
		error(E_L, E_USER, T("Couldn't open a socket on ports %d - %d"),
			orig, port - 1);
		return -1;
	} 

/*
 *	Determine the full URL address to access the home page for this web server
 */
	websPort = port;
	bfreeSafe(B_L, websHostUrl);
	bfreeSafe(B_L, websIpaddrUrl);
	websIpaddrUrl = websHostUrl = NULL;

	if (port == 80) {
		websHostUrl = bstrdup(B_L, websHost);
		websIpaddrUrl = bstrdup(B_L, websIpaddr);
	} else {
		fmtAlloc(&websHostUrl, WEBS_MAX_URL + 80, T("%s:%d"), websHost, port);
		fmtAlloc(&websIpaddrUrl, WEBS_MAX_URL + 80, T("%s:%d"), 
			websIpaddr, port);
	}
	trace(0, T("webs: Listening for HTTP requests at address %s port %d\n"),
		websIpaddrUrl,websPort);
#ifdef WIN 
    {
        char url[128];
        sprintf(url,"http://%s",websIpaddrUrl);
        ShellExecute(NULL, "open",url , NULL, NULL, SW_SHOWNORMAL);
    }
#endif   
	return port;
}

/******************************************************************************/
/*
 *	Close webs listen port
 */

void websCloseListen()
{
	if (websListenSock >= 0) {
		socketCloseConnection(websListenSock);
		websListenSock = -1;
	}
	bfreeSafe(B_L, websHostUrl);
	bfreeSafe(B_L, websIpaddrUrl);
	websIpaddrUrl = websHostUrl = NULL;
}

/******************************************************************************/
/*
 *	Accept a connection
 */

int websAccept(int sid, char *ipaddr, int port, int listenSid)
{
	webs_t	wp;
	int		wid;

	a_assert(ipaddr && *ipaddr);
	a_assert(sid >= 0);
	a_assert(port >= 0);

/*
 *	Allocate a new handle for this accepted connection. This will allocate
 *	a webs_t structure in the webs[] list
 */
	if ((wid = websAlloc(sid)) < 0) {
		return -1;
	}
	wp = webs[wid];
	a_assert(wp);
	wp->listenSid = listenSid;

	ascToUni(wp->ipaddr, ipaddr, min(sizeof(wp->ipaddr), strlen(ipaddr) + 1));

/*
 *	Check if this is a request from a browser on this system. This is useful
 *	to know for permitting administrative operations only for local access
 */
	if (gstrcmp(wp->ipaddr, T("127.0.0.1")) == 0 || 
			gstrcmp(wp->ipaddr, websIpaddr) == 0 || 
			gstrcmp(wp->ipaddr, websHost) == 0) {
		wp->flags |= WEBS_LOCAL_REQUEST;
	}

/*
 *	Arrange for websSocketEvent to be called when read data is available
 */
	socketCreateHandler(sid, SOCKET_READABLE, websSocketEvent, (int) wp);

/*
 *	Arrange for a timeout to kill hung requests
 */
	wp->timeout = emfSchedCallback(WEBS_TIMEOUT, websTimeout, (void *) wp);
	trace(8, T("webs: accept request\n"));
	return 0;
}

/******************************************************************************/
/*
 *	The webs socket handler.  Called in response to I/O. We just pass control
 *	to the relevant read or write handler. A pointer to the webs structure
 *	is passed as an (int) in iwp.
 */

static void websSocketEvent(int sid, int mask, int iwp)
{
	webs_t	wp;

	wp = (webs_t) iwp;
	a_assert(wp);

	if (! websValid(wp)) {
		return;
	}

	if (mask & SOCKET_READABLE) {
		websReadEvent(wp);
	} 
	if (mask & SOCKET_WRITABLE) {
		if (websValid(wp) && wp->writeSocket) {
			(*wp->writeSocket)(wp);
		}
	} 
}

/******************************************************************************/
/*
 *	The webs read handler. This is the primary read event loop. It uses a
 *	state machine to track progress while parsing the HTTP request. 
 *	Note: we never block as the socket is always in non-blocking mode.
 */

#define WEBS_MAX_SMALL_POST 65536

void websReadEvent(webs_t wp)
{
	char_t 	*text;
	char_t 	*upldUrl;
	char_t	*newPost;
	int		rc, nbytes, len, done, fd;

	a_assert(wp);
	a_assert(websValid(wp));

/*
 *	Read as many lines as possible. socketGets is called to read the header
 *	and socketRead is called to read posted data.
 */
	text = NULL;
	upldUrl = NULL;
	newPost = NULL;
	fd = -1;
	for (done = 0; !done; ) {
		if (text) {
			bfree(B_L, text);
			text = NULL;
		}

/*
 *		Get more input into "text". Returns 0, if more data is needed
 *		to continue, -1 if finished with the request, or 1 if all 
 *		required data is available for current state.
 */
		while ((rc = websGetInput(wp, &text, &nbytes)) == 0) {
			;
		}

/*
 *		websGetInput returns -1 if it finishes with the request
 */
		if (rc < 0) {
			break;
		}
		websSetTimeMark(wp);

/*
 *		This is the state machine for the web server. 
 */
		switch(wp->state) {
		case WEBS_BEGIN:
/*
 *			Parse the first line of the Http header
 */
			if (websParseFirst(wp, text) < 0) {
				done++;
				break;
			}
			wp->state = WEBS_HEADER;
			break;
		
		case WEBS_HEADER:
/*
 *			Store more of the HTTP header. Reject oversized headers explicitly.
 */
			if (ringqLen(&wp->header) + gstrlen(text) + 2 >= WEBS_MAX_HEADER) {
				websError(wp, 400, T("Header too large"));
				done++;
				break;
			}
			if (ringqLen(&wp->header) > 0) {
				ringqPutStr(&wp->header, T("\n"));
			}
			ringqPutStr(&wp->header, text);
			break;

		case WEBS_POST_CLEN:
/*
 *			POST request with content specified by a content length.
 */
#ifndef __NO_CGI_BIN
			if (wp->flags & WEBS_CGI_REQUEST) {
				if (wp->clen > WEBS_MAX_SMALL_POST || wp->lenPostData + nbytes > WEBS_MAX_SMALL_POST) {
					websError(wp, 400, T("CGI POST body too large"));
					done++;
					break;
				}
				if (fd == -1 && wp->cgiStdin != NULL) {
					fd = gopen(wp->cgiStdin, O_CREAT | O_WRONLY | O_APPEND | O_BINARY,
						0600);
#ifndef __NO_FCNTL
					if (fd >= 0) {
						fcntl(fd, F_SETFD, FD_CLOEXEC);
					}
#endif
				}
				if (fd < 0) {
					websError(wp, 500, T("Unable to open CGI input"));
					done++;
					break;
				}
				gwrite(fd, text, nbytes);
				wp->lenPostData += nbytes;
			} else {
#endif
				upldUrl = wp->path;
				while (upldUrl && *upldUrl == '/' && *(upldUrl + 1) == '/') {
					upldUrl++;
				}
				if ((upldUrl && strcmp(upldUrl, "/goform/upldImage") == 0) || (wp->flags & WEBS_HNAP_FW_UPGRADE))
				{
					int isAuth = websVerifyUploadAuth(wp);
					int idleRetries = 0;
					int flashSize = getFlashSize();
					int maxUpload = (flashSize > 0) ? (flashSize + 0x10000) : (KERNEL_MTD_PARTITION_SIZE + 0x10000);
					char *buffer = NULL;
					extern long websReadMonotonicSec(void);
					long uploadStart = websReadMonotonicSec();

					printf("getFlashSize: %d\n", flashSize);
					printf("wp->clen: %d\n", wp->clen);

					if (!isAuth) {
						websError(wp, 401, T("Unauthorized"));
						done++;
						break;
					}
					if (!websCheckSameOrigin(wp)) {
						websError(wp, 403, T("Forbidden: Cross-origin request rejected"));
						done++;
						break;
					}
					{
						FILE *upFlag = fopen("/var/firmware_upgrading", "w");
						if (upFlag != NULL) {
							fputs("1\n", upFlag);
							fclose(upFlag);
						}
					}
					if (gMTBurnParams.burnState <= error_e && wp->FileContentLen >= 0 &&
						wp->clen >= 0 && wp->clen <= maxUpload) {
						websDropKernelCaches();
						buffer = (char *)malloc((size_t)(wp->clen + wp->lenPostData + 1));
						if (buffer == NULL) {
							/* Reclaim RAM on 32MB hardware by stopping non-essential daemons and retrying once */
							system("killall upnpd udhcpc wpa_supplicant wsccmd >/dev/null 2>&1");
							websDropKernelCaches();
							buffer = (char *)malloc((size_t)(wp->clen + wp->lenPostData + 1));
						}
					}
					if (gMTBurnParams.burnState > error_e || wp->FileContentLen < 0 ||
						wp->clen < 0 || wp->clen > maxUpload || buffer == NULL)
					{
						if (gMTBurnParams.burnState <= error_e) {
							unlink("/var/firmware_upgrading");
							gMTBurnParams.burnState = error_e;
							gMTBurnParams.precentComplete = -1;
						}
						if (gMTBurnParams.burnState > error_e) {
							websError(wp, 503, T("Firmware upgrade already in progress"));
						} else if (wp->clen > maxUpload) {
							websError(wp, 400, T("File too large"));
						} else {
							websError(wp, 400, T("Insufficient memory for upload"));
						}
						done++;
						break;
					}
					{
						/* Reset burnState and precentComplete so status polling sees active upload */
						gMTBurnParams.burnState = 0;
						gMTBurnParams.precentComplete = 0;
						if (wp->postData)
						{
							memcpy(buffer, wp->postData, wp->lenPostData);
							if (wp->flags & WEBS_SYS_MALLOC_POST) {
								free(wp->postData);
							} else {
								bfree(B_L, wp->postData);
							}
						}
						memcpy(buffer + wp->lenPostData, text, nbytes);
						wp->lenPostData += nbytes;
						buffer[wp->lenPostData] = '\0';
						wp->postData = buffer;
						wp->flags |= WEBS_SYS_MALLOC_POST;
						/* read all data that was left */
						wp->clen -= nbytes;
						while (wp->clen > 0)
						{
							if ((websReadMonotonicSec() - uploadStart) > 120L) {
								break;
							}
							nbytes = socketRead(wp->sid, wp->postData + wp->lenPostData, wp->clen);
							if (nbytes > 0) {
								wp->clen -= nbytes;
								wp->lenPostData += nbytes;
								wp->postData[wp->lenPostData] = '\0';
								idleRetries = 0;
							} else if (nbytes == 0 && !socketEof(wp->sid)) {
								if (++idleRetries > 200) {
									break;
								}
								socketSelect(wp->sid, 100);
							} else {
								/* Fatal error or EOF */
								break;
							}
						}
						if (wp->clen <= 0) {
							wp->flags |= WEBS_POST_DATA;
							websUrlHandlerRequest(wp);
							done++;
							break;
						} else {
							/* Incomplete upload / early disconnect (W-08) */
							unlink("/var/firmware_upgrading");
							if (gMTBurnParams.burnState <= error_e) {
								gMTBurnParams.burnState = error_e;
								gMTBurnParams.precentComplete = -1;
							}
							websError(wp, 400, T("Incomplete upload"));
							done++;
							break;
						}
					}
				} else {
					if (wp->lenPostData + wp->clen > WEBS_MAX_SMALL_POST || wp->lenPostData + nbytes > WEBS_MAX_SMALL_POST) {
						websError(wp, 400, T("Request body too large"));
						done++;
						break;
					}
					if (wp->postData) {
						newPost = brealloc(B_L, wp->postData, (wp->lenPostData + nbytes + 1) * sizeof(char_t));
						if (newPost == NULL) {
							websError(wp, 503, T("Insufficient memory"));
							done++;
							break;
						}
						wp->postData = newPost;
						memcpy(&wp->postData[wp->lenPostData], text, nbytes);
						wp->lenPostData += nbytes;
						wp->postData[wp->lenPostData] = '\0';
					} else {
						newPost = balloc(B_L, (nbytes + 1) * sizeof(char_t));
						if (newPost == NULL) {
							websError(wp, 503, T("Insufficient memory"));
							done++;
							break;
						}
						memcpy(newPost, text, nbytes);
						newPost[nbytes] = '\0';
						wp->postData = newPost;
						wp->lenPostData = nbytes;
					}
				}
#ifndef __NO_CGI_BIN
			}
#endif
/*
 *			Calculate how much more post data is to be read.
 */
			wp->flags |= WEBS_POST_DATA;
			wp->clen -= nbytes;
			if (wp->clen > 0) {
				if (nbytes > 0) {
					break;
				}
				done++;
				break;
			}
/*
 *			No more data so process the request, (but be sure to close
 *			the input file first!).
 */
			if (fd != -1) {
				gclose(fd);
				fd = -1;
			}
			websUrlHandlerRequest(wp);
			done++;
			break;

		case WEBS_POST:
/*
 *			POST without content-length specification
 */

#ifndef __NO_CGI_BIN
			if (wp->flags & WEBS_CGI_REQUEST) {
				if (wp->lenPostData + (int)gstrlen(text) > WEBS_MAX_SMALL_POST) {
					websError(wp, 413, T("Request Entity Too Large"));
					done++;
					break;
				}
				if (fd == -1 && wp->cgiStdin != NULL) {
					fd = gopen(wp->cgiStdin, O_CREAT | O_WRONLY | O_APPEND | O_BINARY,
						0600);
#ifndef __NO_FCNTL
					if (fd >= 0) {
						fcntl(fd, F_SETFD, FD_CLOEXEC);
					}
#endif
				}
				if (fd >= 0) {
					int tlen = gstrlen(text);
					gwrite(fd, text, tlen);
					gwrite(fd, T("\n"), sizeof(char_t));
					wp->lenPostData += tlen + 1;
				}
			} else
#endif
			if (wp->lenPostData + (int)gstrlen(text) > WEBS_MAX_SMALL_POST) {
				websError(wp, 413, T("Request Entity Too Large"));
				done++;
				break;
			} else if (wp->query && *wp->query && !(wp->flags & WEBS_POST_DATA)) {
				len = gstrlen(wp->query);
				newPost = brealloc(B_L, wp->query, (len + gstrlen(text) + 2) * sizeof(char_t));
				if (newPost != NULL) {
					wp->query = newPost;
					wp->query[len++] = '&';
					gstrcpy(&wp->query[len], text);
				}
			} else {
				bfreeSafe(B_L, wp->query);
				wp->query = bstrdup(B_L, text);
			}
			wp->flags |= WEBS_POST_DATA;
			done++;
			break;

		default:
			websError(wp, 404, T("Bad state"));
			done++;
			break;
		}
	}

	if (fd != -1) {
		fd = gclose (fd);
	}

	if (text) {
		bfree(B_L, text);
	}
}

/******************************************************************************/
/*
 *	Get input from the browser. Return TRUE (!0) if the request has been 
 *	handled. Return -1 on errors or if the request has been processed, 
 *	1 if input read, and 0 to instruct the caller to call again for more input.
 *
 *	Note: socketRead will Return the number of bytes read if successful. This
 *	may be less than the requested "bufsize" and may be zero. It returns -1 for
 *	errors. It returns 0 for EOF. Otherwise it returns the number of bytes 
 *	read. Since this may be zero, callers should use socketEof() to 
 *	distinguish between this and EOF.
 */

static int websGetInput(webs_t wp, char_t **ptext, int *pnbytes) 
{
	char_t	*text;
	char	buf[WEBS_SOCKET_BUFSIZ+1];
	int		nbytes, len, clen;

	a_assert(websValid(wp));
	a_assert(ptext);
	a_assert(pnbytes);

	*ptext = text = NULL;
	*pnbytes = 0;

/*
 *	If this request is a POST with a content length, we know the number
 *	of bytes to read so we use socketRead().
 */
	if (wp->state == WEBS_POST_CLEN) {
		len = (wp->clen > WEBS_SOCKET_BUFSIZ) ? WEBS_SOCKET_BUFSIZ : wp->clen;
	} else {
		len = 0;
	}

	if (len > 0) {

#ifdef WEBS_SSL_SUPPORT
		if (wp->flags & WEBS_SECURE) {
			nbytes = websSSLRead(wp->wsp, buf, len);
		} else {
			nbytes = socketRead(wp->sid, buf, len);
		}
#else
		nbytes = socketRead(wp->sid, buf, len);
#endif
		if (nbytes < 0) {						/* Error */
			websDone(wp, 0);
			return -1;

		}  else if (nbytes == 0) {				/* EOF or No data available */
			if (socketEof(wp->sid)) {
				websDone(wp, 0);
			}
			return -1;

		} else {								/* Valid data */
/*
 *			Convert to UNICODE if necessary.  First be sure the string 
 *			is NULL terminated.
 */
			buf[nbytes] = '\0';
			if ((text = ballocAscToUni(buf, nbytes)) == NULL) {
				websError(wp, 503, T("Insufficient memory"));
				return -1;
			}
		}

	} else {
#ifdef WEBS_SSL_SUPPORT
		if (wp->flags & WEBS_SECURE) {
			nbytes = websSSLGets(wp->wsp, &text);
		} else {
			nbytes = socketGets(wp->sid, &text);
		}
#else
		nbytes = socketGets(wp->sid, &text);
#endif

		if (nbytes < 0) {
			int eof;
/*
 *			Error, EOF or incomplete
 */
#ifdef WEBS_SSL_SUPPORT
			if (wp->flags & WEBS_SECURE) {
/*
 *				If state is WEBS_BEGIN and the request is secure, a -1 will 
 *				usually	indicate SSL negotiation
 */
				if (wp->state == WEBS_BEGIN) {
					eof = 1;
				} else {
					eof = websSSLEof(wp->wsp);
				}
			} else {
				eof = socketEof(wp->sid);
			}
#else
			eof = socketEof(wp->sid);
#endif

			if (eof) {
/*
 *				If this is a post request without content length, process 
 *				the request as we now have all the data. Otherwise just 
 *				close the connection.
 */
				if (wp->state == WEBS_POST) {
					websUrlHandlerRequest(wp);
				} else {
					websDone(wp, 0);
				}
			} else {
/*
 *				If an error occurred and it wasn't an eof, close the connection
 */
#ifdef HP_FIX
				websDone(wp, 0);
#endif /*HP_FIX*/

				//Add for pass the test of TestDevice.App 11.0.8303.2 - Ricky Cao on Nov. 3 2008
				if(wp->state == WEBS_POST && len==0){
					websError(wp, 500, T("INCORRECT HTTP CONTENT"));
				}
			}
/*
 *			If state is WEBS_HEADER and the ringq is empty, then this is a
 *			simple request with no additional header fields to process and
 *			no empty line terminator.
 */
/*
 *			NOTE: this fix for earlier versions of browsers is troublesome
 *			because if we don't receive the entire header in the first pass
 *			this code assumes we were only expecting a one line header, which
 *			is not necessarily the case. So we weren't processing the whole
 *			header and weren't fufilling requests properly. 
 */
#ifdef UNUSED
			if (wp->state == WEBS_HEADER && ringqLen(&wp->header) <= 0) {
				websParseRequest(wp);
				websUrlHandlerRequest(wp);
			}
#endif
			return -1;

		} else if (nbytes == 0) {
			if (wp->state == WEBS_HEADER) {
/*
 *				Valid empty line, now finished with header
 */
				websParseRequest(wp);
				if ((wp->flags & WEBS_CLEN) && wp->clen < 0) {
					websError(wp, 400, T("Invalid Content-Length"));
					return -1;
				}
				if (wp->flags & WEBS_POST_REQUEST) {
					if (wp->flags & WEBS_CLEN) {
						if (wp->clen == 0) {
							wp->flags |= WEBS_POST_DATA;
							websUrlHandlerRequest(wp);
							return -1;
						}
						wp->state = WEBS_POST_CLEN;
						clen = wp->clen;
					} else {
						wp->state = WEBS_POST;
						clen = 1;
					}
					if (clen > 0) {
/*
 *						Return 0 to get more data.
 */
						return 0;
					}
					return 1;
				}
/*
 *				We've read the header so go and handle the request
 */
				websUrlHandlerRequest(wp);
			}
			return -1;
		}
	}
	a_assert(text);
	a_assert(nbytes > 0);
	*ptext = text;
	*pnbytes = nbytes;
	return 1;
}

/******************************************************************************/
/*
 *	Parse the first line of a HTTP request
 */

static int websParseFirst(webs_t wp, char_t *text)
{
	char_t 	*op, *proto, *protoVer, *url, *host, *query, *path, *port, *ext, *base;
	char_t	*buf;
	int		testPort;

	a_assert(websValid(wp));
	a_assert(text && *text);

/*
 *	Determine the request type: GET, HEAD or POST
 */
	op = gstrtok(text, T(" \t"));
	if (op == NULL || *op == '\0') {
		websError(wp, 400, T("Bad HTTP request"));
		return -1;
	}
	if (gstrcmp(op, T("GET")) != 0) {
		if (gstrcmp(op, T("POST")) == 0) {
			wp->flags |= WEBS_POST_REQUEST;
		} else if (gstrcmp(op, T("HEAD")) == 0) {
			wp->flags |= WEBS_HEAD_REQUEST;
		} else {
			websError(wp, 400, T("Bad request type"));
			return -1;
		}
	}

/*
 *	Store result in the form (CGI) variable store
 */
	websSetVar(wp, T("REQUEST_METHOD"), op);

	url = gstrtok(NULL, T(" \t\n"));
	if (url == NULL || *url == '\0') {
		websError(wp, 400, T("Bad HTTP request"));
		return -1;
	}
	protoVer = gstrtok(NULL, T(" \t\n"));

/*
 *	Parse the URL and store all the various URL components. websUrlParse
 *	returns an allocated buffer in buf which we must free. We support both
 *	proxied and non-proxied requests. Proxied requests will have http://host/
 *	at the start of the URL. Non-proxied will just be local path names.
 */
	host = path = port = proto = query = ext = NULL;
	if (websUrlParse(url, &buf, &host, &path, &port, &query, &proto, 
			NULL, &ext) < 0) {
		websError(wp, 400, T("Bad URL format"));
		return -1;
	}

	wp->url = bstrdup(B_L, url);
	wp->query = bstrdup(B_L, query);
	wp->host = bstrdup(B_L, host);
	wp->path = bstrdup(B_L, path);
	if (wp->path) {
		websCondenseMultipleChars(wp->path, '/');
	}
	wp->protocol = bstrdup(B_L, proto);
	wp->protoVersion = bstrdup(B_L, protoVer);

#ifndef __NO_CGI_BIN
	if (wp->path != NULL && (gstrcmp(wp->path, T("/cgi-bin")) == 0 ||
		gstrncmp(wp->path, T("/cgi-bin/"), 9) == 0)) {
		wp->flags |= WEBS_CGI_REQUEST;
		if (wp->flags & WEBS_POST_REQUEST) {
			wp->cgiStdin = websGetCgiCommName();
		}
	}
#endif
	
    /* LohCT: Initialize to NULL */
    wp->postData = NULL;
	wp->lenPostData = 0;

	if ((testPort = socketGetPort(wp->listenSid)) >= 0) {
		wp->port = testPort;
	} else {
		wp->port = gatoi(port);
	}

	if (gstrcmp(ext, T(".asp")) == 0) {
		wp->flags |= WEBS_ASP;
	} else if (gstrcmp(ext, T(".js")) == 0 && wp->path != NULL) {
		/* Only func.js contains ASP tags; keep static .js files cacheable without ASP buffering */
		base = gstrrchr(wp->path, '/');
		base = (base != NULL) ? (base + 1) : wp->path;
		if (gstrcmp(base, T("func.js")) == 0) {
			wp->flags |= WEBS_ASP;
		}
	}
	bfree(B_L, buf);

	websUrlType(url, wp->type, TSZ(wp->type));

#ifdef WEBS_PROXY_SUPPORT
/*
 *	Determine if this is a request for local webs data. If it is not a proxied 
 *	request from the browser, we won't see the "http://" or the system name, so
 *	we assume it must be talking to us directly for local webs data.
 *	Note: not fully implemented yet.
 */
	if (gstrstr(wp->url, T("http://")) == NULL || 
		((gstrcmp(wp->host, T("localhost")) == 0 || 
			gstrcmp(wp->host, websHost) == 0) && (wp->port == websPort))) {
		wp->flags |= WEBS_LOCAL_PAGE;
		if (gstrcmp(wp->path, T("/")) == 0) {
			wp->flags |= WEBS_HOME_PAGE;
		}
	}
#endif

	ringqFlush(&wp->header);
	return 0;
}

/******************************************************************************/
/*
 *	Parse a full request
 */

#define isgoodchar(s) (gisalnum((s)) || ((s) == '/') || ((s) == '_') || \
						((s) == '.')  || ((s) == '-') )

static void websParseRequest(webs_t wp)
{
	char_t	*authType, *upperKey, *cp, *browser, *lp, *key, *value;
	int b64Decode_len=0; //Add for HNAP - Ricky Cao

	a_assert(websValid(wp));

/*
 *	Define default CGI values
 */
	websSetVar(wp, T("HTTP_AUTHORIZATION"), T(""));

/* 
 *	Parse the header and create the Http header keyword variables
 *	We rewrite the header as we go for non-local requests.  NOTE: this
 * 	modifies the header string directly and tokenizes each line with '\0'.
 */
	browser = NULL;
	for (lp = (char_t*) wp->header.servp; lp && *lp; ) {
		cp = lp;
		if ((lp = gstrchr(lp, '\n')) != NULL) {
			lp++;
		}

		if ((key = gstrtok(cp, T(": \t\n"))) == NULL) {
			continue;
		}

		if ((value = gstrtok(NULL, T("\n"))) == NULL) {
			value = T("");
		}

		while (gisspace(*value)) {
			value++;
		}
		strlower(key);

/*
 *		Create a variable (CGI) for each line in the header
 */
		fmtAlloc(&upperKey, (gstrlen(key) + 6), T("HTTP_%s"), key);
		if (upperKey != NULL) {
			for (cp = upperKey; *cp; cp++) {
				if (*cp == '-')
					*cp = '_';
			}
			strupper(upperKey);
			websSetVar(wp, upperKey, value);
			bfree(B_L, upperKey);
		}

/*
 *		Track the requesting agent (browser) type
 */
		if (gstrcmp(key, T("user-agent")) == 0) {
			bfreeSafe(B_L, wp->userAgent);
			wp->userAgent = bstrdup(B_L, value);

/*
 *		Parse the user authorization. ie. password
 */
		} else if (gstricmp(key, T("authorization")) == 0) {
			bfreeSafe(B_L, wp->authType);
			wp->authType = NULL;
			bfreeSafe(B_L, wp->userName);
			wp->userName = NULL;
			bfreeSafe(B_L, wp->password);
			wp->password = NULL;
#ifdef DIGEST_ACCESS_SUPPORT
			bfreeSafe(B_L, wp->realm); wp->realm = NULL;
			bfreeSafe(B_L, wp->uri); wp->uri = NULL;
			bfreeSafe(B_L, wp->digest); wp->digest = NULL;
			bfreeSafe(B_L, wp->opaque); wp->opaque = NULL;
			bfreeSafe(B_L, wp->nonce); wp->nonce = NULL;
			bfreeSafe(B_L, wp->nc); wp->nc = NULL;
			bfreeSafe(B_L, wp->cnonce); wp->cnonce = NULL;
			bfreeSafe(B_L, wp->qop); wp->qop = NULL;
#endif
			wp->flags &= ~(WEBS_AUTH_BASIC | WEBS_AUTH_DIGEST);

			if(strlen(value)==0){
				printf("WARNING: The value for authorization header is NULL..\n");
				wp->userName = bstrdup(B_L, T(""));
				wp->password = bstrdup(B_L, T(""));
				wp->flags |= WEBS_AUTH_BASIC;
			}else{
			authType = bstrdup (B_L, value);
			if (authType == NULL) {
				websError(wp, 503, T("Insufficient memory"));
				return;
			}
			cp = authType;
			while (*cp && gisalpha(*cp)) {
				cp++;
			}
			*cp = '\0';

			wp->authType = bstrdup(B_L, authType);
			bfree(B_L, authType);

			if (wp->authType && gstricmp(wp->authType, T("basic")) == 0) {
				char_t	userAuth[FNAMESIZE];
				if ((cp = gstrchr(value, ' ')) != NULL) {
					*cp = '\0';
					bfreeSafe(B_L, wp->authType);
					wp->authType = bstrdup(B_L, value);
					b64Decode_len= b64_decode(++cp, userAuth, sizeof(userAuth) - 1);
				} else {
					b64Decode_len = b64_decode(value, userAuth, sizeof(userAuth) - 1);
				}
				userAuth[b64Decode_len]='\0';

				if ((cp = gstrchr(userAuth, ':')) != NULL) {
					*cp++ = '\0';
				}
				if (cp) {
					wp->userName = bstrdup(B_L, userAuth);
					wp->password = bstrdup(B_L, cp);
				} else {
					wp->userName = bstrdup(B_L, T(""));
					wp->password = bstrdup(B_L, T(""));
				}
				wp->flags |= WEBS_AUTH_BASIC;
			} else {
#ifdef DIGEST_ACCESS_SUPPORT
				char_t *np;
				char_t tp;
				char_t *vp;
				char_t *npv;
				char_t tpv;
				wp->flags |= WEBS_AUTH_DIGEST;
 				cp = value;
				while (*cp && isgoodchar(*cp)) {
					cp++;
				}
				while (*cp && !isgoodchar(*cp)) {
					cp++;
				}

				vp = (*cp != '\0') ? gstrchr(cp, '=') : NULL;
				while (vp) {
					np = cp;
					while (*np && isgoodchar(*np)) {
						np++;
					}
					tp = *np;
					*np = 0;

					vp++;
					while (*vp && !isgoodchar(*vp)) {
						vp++;
					}
					if (*vp == '\0') {
						*np = tp;
						break;
					}

					npv = vp;
					while (*npv && isgoodchar(*npv)) {
						npv++;
					}
					tpv = *npv;
					*npv = 0;

					if (gstricmp(cp, T("username")) == 0) {
						bfreeSafe(B_L, wp->userName);
						wp->userName = bstrdup(B_L, vp);
					} else if (gstricmp(cp, T("response")) == 0) {
						bfreeSafe(B_L, wp->digest);
						wp->digest = bstrdup(B_L, vp);
					} else if (gstricmp(cp, T("opaque")) == 0) {
						bfreeSafe(B_L, wp->opaque);
						wp->opaque = bstrdup(B_L, vp);
					} else if (gstricmp(cp, T("uri")) == 0) {
						bfreeSafe(B_L, wp->uri);
						wp->uri = bstrdup(B_L, vp);
					} else if (gstricmp(cp, T("realm")) == 0) {
						bfreeSafe(B_L, wp->realm);
						wp->realm = bstrdup(B_L, vp);
					} else if (gstricmp(cp, T("nonce")) == 0) {
						bfreeSafe(B_L, wp->nonce);
						wp->nonce = bstrdup(B_L, vp);
					} else if (gstricmp(cp, T("nc")) == 0) {
						bfreeSafe(B_L, wp->nc);
						wp->nc = bstrdup(B_L, vp);
					} else if (gstricmp(cp, T("cnonce")) == 0) {
						bfreeSafe(B_L, wp->cnonce);
						wp->cnonce = bstrdup(B_L, vp);
					} else if (gstricmp(cp, T("qop")) == 0) {
						bfreeSafe(B_L, wp->qop);
						wp->qop = bstrdup(B_L, vp);
					}

					*np = tp;
					*npv = tpv;

 					cp = npv;
					while (*cp && isgoodchar(*cp)) {
						cp++;
					}
					while (*cp && !isgoodchar(*cp)) {
						cp++;
					}

					if (*cp) {
						vp = gstrchr(cp, '=');
					} else {
						vp = NULL;
					}
				}
#endif /* DIGEST_ACCESS_SUPPORT */
			}
				}
/*
 *		Parse the content length
 */
		} else if (gstrcmp(key, T("content-length")) == 0) {
			char *endp = NULL;
			long clenVal;
			errno = 0;
			clenVal = strtol(value, &endp, 10);
			if (errno == ERANGE || endp == value || clenVal < 0 || clenVal > 0x4000000L) {
				wp->clen = -1;
				wp->flags |= WEBS_CLEN;
			} else {
				while (*endp == ' ' || *endp == '\t' || *endp == '\r') {
					endp++;
				}
				if (*endp != '\0') {
					wp->clen = -1;
					wp->flags |= WEBS_CLEN;
				} else if ((wp->flags & WEBS_CLEN) && wp->clen != (int)clenVal) {
					wp->clen = -1;
				} else if (wp->clen != -1) {
					wp->clen = (int)clenVal;
					wp->flags |= WEBS_CLEN;
					websSetVar(wp, T("CONTENT_LENGTH"), value);
				}
			}

/*
 *		Parse the content type
 */
		} else if (gstrcmp(key, T("content-type")) == 0) {
			websSetVar(wp, T("CONTENT_TYPE"), value);
			if (gstrncmp(value, CTYPE_MULTIPART, gstrlen(CTYPE_MULTIPART)) == 0) {
				char_t* p;
				wp->flags |= WEBS_MULTIPART_FORM;
				if ((p = gstrstr(value, BOUNDARY_KWD)) != NULL) {
					p += gstrlen(BOUNDARY_KWD);
					if (*p == '"') {
						char_t *endq;
						p++;
						if ((endq = gstrchr(p, '"')) != NULL) {
							*endq = '\0';
						}
					} else {
						char_t *endp = p;
						while (*endp != '\0' && *endp != ';' && *endp != ' ' &&
						       *endp != '\t' && *endp != '\r' && *endp != '\n') {
							endp++;
						}
						*endp = '\0';
					}
					bfreeSafe(B_L, wp->multiPartBoundary);
					wp->multiPartBoundary = balloc(B_L, gstrlen(p) + 3);
					if (wp->multiPartBoundary != NULL) {
						gsprintf(wp->multiPartBoundary, "--%s", p);
					}
				}
			}
#ifdef WEBS_KEEP_ALIVE_SUPPORT
		} else if (gstrcmp(key, T("connection")) == 0) {
			strlower(value);
			if (gstrcmp(value, T("keep-alive")) == 0) {
				wp->flags |= WEBS_KEEP_ALIVE;
			}
#endif

#ifdef WEBS_PROXY_SUPPORT
		} else if (gstrcmp(key, T("pragma")) == 0) {
			char_t	tmp[256];
			gstrncpy(tmp, value, TSZ(tmp));
			strlower(tmp);
			if (gstrstr(tmp, T("no-cache"))) {
				wp->flags |= WEBS_DONT_USE_CACHE;
			}
#endif /* WEBS_PROXY_SUPPORT */

/*
 *		Store the cookie
 */
		} else if (gstrcmp(key, T("cookie")) == 0) {
			wp->flags |= WEBS_COOKIE;
			bfreeSafe(B_L, wp->cookie);
			wp->cookie = bstrdup(B_L, value);

#ifdef WEBS_IF_MODIFIED_SUPPORT
/*
 *		See if the local page has been modified since the browser last
 *		requested this document. If not, just return a 302
 */
		} else if (gstrcmp(key, T("if-modified-since")) == 0) {
			char_t *cmd;
			time_t tip = 0;

			if ((cp = gstrchr(value, ';')) != NULL) {
				*cp = '\0';
			}

			fmtAlloc(&cmd, 64, T("%s"), value);

			if ((wp->since = dateParse(tip, cmd)) != 0) {
				wp->flags |= WEBS_IF_MODIFIED;
			}

			bfreeSafe(B_L, cmd);
#endif /* WEBS_IF_MODIFIED_SUPPORT */
		}
		//Add for HNAP firmware upgrade - Ricky Cao
		else if (gstrcmp(key, T("soapaction")) == 0) {
			if (wp->path != NULL && (gstrcmp(wp->path, T("/HNAP1")) == 0 || gstrncmp(wp->path, T("/HNAP1/"), 7) == 0) && gstrstr(value, T("FirmwareUpload"))){
				printf("This is a HNAP Firmware Upload request !!\n");
				wp->flags |= WEBS_HNAP_FW_UPGRADE;
			}
		}
		// - Ricky Cao
	}
}

/******************************************************************************/
/*
 *	Set the variable (CGI) environment for this request. Create variables
 *	for all standard CGI variables. Also decode the query string and create
 *	a variable for each name=value pair.
 */

static int isReservedCgiVar(char_t *k)
{
	if (k == NULL) {
		return 0;
	}
	if (strncasecmp(k, T("HTTP_"), 5) == 0 ||
		strncasecmp(k, T("SERVER_"), 7) == 0 ||
		strncasecmp(k, T("REMOTE_"), 7) == 0 ||
		strncasecmp(k, T("CONTENT_"), 8) == 0 ||
		gstricmp(k, T("REQUEST_METHOD")) == 0 ||
		gstricmp(k, T("QUERY_STRING")) == 0 ||
		gstricmp(k, T("PATH_INFO")) == 0 ||
		gstricmp(k, T("PATH_TRANSLATED")) == 0 ||
		gstricmp(k, T("SCRIPT_NAME")) == 0 ||
		gstricmp(k, T("GATEWAY_INTERFACE")) == 0 ||
		gstricmp(k, T("CGI_WEB_VAR_FILE")) == 0) {
		return 1;
	}
	return 0;
}

void websSetEnv(webs_t wp)
{
	char_t	portBuf[8];
	char_t	*keyword, *value, *valCheck, *valNew, *tmpQuery;
    int len;
/*	char_t*	startOfQuery; */	

	a_assert(websValid(wp));

	websSetVar(wp, T("QUERY_STRING"), wp->query);
	websSetVar(wp, T("GATEWAY_INTERFACE"), T("CGI/1.1"));
	websSetVar(wp, T("SERVER_HOST"), websHost);
	websSetVar(wp, T("SERVER_NAME"), websHost);
	websSetVar(wp, T("SERVER_URL"), websHostUrl);
	websSetVar(wp, T("REMOTE_HOST"), wp->ipaddr);
	websSetVar(wp, T("REMOTE_ADDR"), wp->ipaddr);
	websSetVar(wp, T("PATH_INFO"), wp->path);
	stritoa(websPort, portBuf, sizeof(portBuf));
	websSetVar(wp, T("SERVER_PORT"), portBuf);
	websSetVar(wp, T("SERVER_ADDR"), websIpaddr);
	fmtAlloc(&value, FNAMESIZE, T("%s/%s"), WEBS_NAME, WEBS_VERSION);
	websSetVar(wp, T("SERVER_SOFTWARE"), value);
	bfreeSafe(B_L, value);
	websSetVar(wp, T("SERVER_PROTOCOL"), wp->protoVersion);
#ifdef WIN
    websSetVar(wp, T("SERVER_TYPE"),T("WIN"));
#else
    websSetVar(wp, T("SERVER_TYPE"),T("LINUX"));
#endif
    /* multipart */
    if (wp->flags & WEBS_MULTIPART_FORM) {
    /*
    * In case of file upload, the query field contains multiple
    * parts. One of them contains the content of the uploaded file.
    * Here we keep in the query field just this file content and
    * ignore all other parts.
        */
        extractUploadedFileContent(wp);
    } else {
        if (wp->postData) {
            if (wp->query) {
                if (wp->query[0]) {
/*
 *					Special case where the POST request also had query data
 *					specified in the URL, ie. url?query_data. In this case
 *					the URL query data is separated by a '&' from the posted
 *					query data.
 */
					len = gstrlen(wp->query);
                    tmpQuery = brealloc(B_L, wp->query, (len + wp->lenPostData +
						2) * sizeof(char_t));
                    if (tmpQuery) {
                        wp->query = tmpQuery;
                        wp->query[len++] = '&';
                        memcpy(&wp->query[len], wp->postData, wp->lenPostData);
                        wp->query[len + wp->lenPostData] = '\0';
                    }
				} else {
                    len = gstrlen(wp->query);
                    tmpQuery = brealloc(B_L, wp->query, (len + wp->lenPostData +
						1) * sizeof(char_t));
                    if (tmpQuery) {
                        wp->query = tmpQuery;
                        memcpy(&wp->query[len], wp->postData, wp->lenPostData);
                        wp->query[len + wp->lenPostData] = '\0';
                    }
                }
			} else {
                wp->query = balloc(B_L, wp->lenPostData + 1);
                if (wp->query) {
                    memcpy(wp->query, wp->postData, wp->lenPostData);
                    wp->query[wp->lenPostData] = '\0';
                }
			}
        }
    }
/*
 *	Decode and create an environment query variable for each query keyword.
 *	We split into pairs at each '&', then split pairs at the '='.
 *	Note: we rely on wp->decodedQuery preserving the decoded values in the
 *	symbol table.
 */

/* 
	BUG DESCRIPTION **************************************************************************


	Due to the call to websDecodeUrl in websUrlParse (url.c) the wp->query string is allready decoded,
	meaning that if there was a & sign in the paramters passed to the web, they could mess up the query
	string.

	The solution is simply use the url instead of the wp-query to tokenize the parameters at this point.


	startOfQuery = strchr(wp->url,'?');
	if (startOfQuery)
		startOfQuery++;

	wp->decodedQuery = bstrdup(B_L, strchr(wp->url,'?')+1);

	In addition, we need to make sure that wp->query contains the query before the decoding, and wp-decodedQuery
	contains the decoded query.
 
    END OF BUG DESCRIPTION ****************************************************************
*/


	bfreeSafe(B_L, wp->decodedQuery);
	wp->decodedQuery = bstrdup(B_L, wp->query);
	keyword = gstrtok(wp->decodedQuery, T("&"));
	while (keyword != NULL) {
		if ((value = gstrchr(keyword, '=')) != NULL) {
			*value++ = '\0';
			websDecodeUrl(keyword, keyword, gstrlen(keyword));
			websDecodeUrl(value, value, gstrlen(value));
		} else {
			websDecodeUrl(keyword, keyword, gstrlen(keyword));
			value = T("");
		}

		if (*keyword && !isReservedCgiVar(keyword)) {
			if ((valCheck = websGetVar(wp, keyword, NULL)) != 0) {
				fmtAlloc(&valNew, 256, T("%s %s"), valCheck, value);
				if (valNew != NULL) {
					websSetVar(wp, keyword, valNew);
					bfreeSafe(B_L, valNew);
				}
			} else {
				websSetVar(wp, keyword, value);
			}
		}
		keyword = gstrtok(NULL, T("&"));
	}

#ifdef EMF
/*
 *	Add GoAhead Embedded Management Framework defines
 */
	websSetEmfEnvironment(wp);
#endif
}

/******************************************************************************/
/*
 *	Define a webs (CGI) variable for this connection. Also create in relevant
 *	scripting engines. Note: the incoming value may be volatile. 
 */

void websSetVar(webs_t wp, char_t *var, char_t *value)
{
	value_t		 v;

	a_assert(websValid(wp));

/*
 *	value_instring will allocate the string if required.
 */
	if (value) {
		v = valueString(value, VALUE_ALLOCATE);
	} else {
		v = valueString(T(""), VALUE_ALLOCATE);
	}
	symEnter(wp->cgiVars, var, v, 0);
}

/******************************************************************************/
/*
 *	Return TRUE if a webs variable exists for this connection.
 */

int websTestVar(webs_t wp, char_t *var)
{
	sym_t		*sp;

	a_assert(websValid(wp));

	if (var == NULL || *var == '\0') {
		return 0;
	}

	if ((sp = symLookup(wp->cgiVars, var)) == NULL) {
		return 0;
	}
	return 1;
}

/******************************************************************************/
/*
 *	Get a webs variable but return a default value if string not found.
 *	Note, defaultGetValue can be NULL to permit testing existence.
 */

char_t *websGetVar(webs_t wp, char_t *var, char_t *defaultGetValue)
{
	sym_t	*sp;

	a_assert(websValid(wp));
	a_assert(var && *var);
 
	if ((sp = symLookup(wp->cgiVars, var)) != NULL) {
		a_assert(sp->content.type == string);
		if (sp->content.value.string) {
			return sp->content.value.string;
		} else {
			return T("");
		}
	}
	return defaultGetValue;
}

/******************************************************************************/
/*
 *	Return TRUE if a webs variable is set to a given value
 */

int websCompareVar(webs_t wp, char_t *var, char_t *value)
{
	a_assert(websValid(wp));
	a_assert(var && *var);
 
	if (gstrcmp(value, websGetVar(wp, var, T(" __UNDEF__ "))) == 0) {
		return 1;
	}
	return 0;
}

/******************************************************************************/
/*
 *	Cancel the request timeout. Note may be called multiple times.
 */

void websTimeoutCancel(webs_t wp)
{
	a_assert(websValid(wp));

	if (wp->timeout >= 0) {
		emfUnschedCallback(wp->timeout);
		wp->timeout = -1;
	}
}

/******************************************************************************/
/*
 *	Output a HTTP response back to the browser. If redirect is set to a 
 *	URL, the browser will be sent to this location.
 */

void websResponse(webs_t wp, int code, char_t *message, char_t *redirect)
{
	char_t		*date;

	a_assert(websValid(wp));

/*
 *	IE3.0 needs no Keep Alive for some return codes.
 */
	wp->flags &= ~WEBS_KEEP_ALIVE;

/*
 *	Only output the header if a header has not already been output.
 */
	if ( !(wp->flags & WEBS_HEADER_DONE)) {
		wp->flags |= WEBS_HEADER_DONE;
/*
 *		Redirect behaves much better when sent with HTTP/1.0
 */
		if (redirect != NULL) {
			websWrite(wp, T("HTTP/1.0 %d %s\r\n"), code, websErrorMsg(code));
		} else {
			websWrite(wp, T("HTTP/1.1 %d %s\r\n"), code, websErrorMsg(code));
		}

/*		
 *		By license terms the following line of code must not be modified.
 */
		websWrite(wp, T("Server: %s\r\n"), WEBS_NAME);

/*		
 *		Timestamp/Date is usually the next to go
 */
		if ((date = websGetDateString(NULL)) != NULL) {
			websWrite(wp, T("Date: %s\r\n"), date);
			bfree(B_L, date);
		}
/*
 *		If authentication is required, send the auth header info
 */
		if (code == 401) {
			if (!(wp->flags & WEBS_AUTH_DIGEST)) {
				websWrite(wp, T("WWW-Authenticate: Basic realm=\"%s\"\r\n"), 
					websGetRealm());
#ifdef DIGEST_ACCESS_SUPPORT
			} else {
				char_t *nonce, *opaque;

            /* $$$ before... (note commas instead of semicolons...)
				nonce = websCalcNonce(wp), 
				opaque = websCalcOpaque(wp), 
            $$$ after */
				nonce = websCalcNonce(wp);
				opaque = websCalcOpaque(wp); 
            /* ...$$$ end */
				websWrite(wp, 
					T("WWW-Authenticate: Digest realm=\"%s\", domain=\"%s\",")
					T("qop=\"%s\", nonce=\"%s\", opaque=\"%s\",")
					T("algorithm=\"%s\", stale=\"%s\"\r\n"), 
					websGetRealm(),
					websGetHostUrl(),
					T("auth"),
					nonce,
					opaque, T("MD5"), T("FALSE"));
				bfree(B_L, nonce);
				bfree(B_L, opaque);
#endif
			}
		}

		websWrite(wp, T("Connection: close\r\n"));

		websWrite(wp, T("Pragma: no-cache\r\nCache-Control: no-cache\r\n"));
		websWrite(wp, T("Content-Type: text/html\r\n"));
/*
 *		We don't do a string length here as the message may be multi-line. 
 *		Ie. <CR><LF> will count as only one and we will have a content-length 
 *		that is too short.
 *
 *		websWrite(wp, T("Content-Length: %s\r\n"), message);
 */
		if (redirect) {
			websWrite(wp, T("Location: %s\r\n"), redirect);
		}
		websWrite(wp, T("\r\n"));
	}

/*
 *	If the browser didn't do a HEAD only request, send the message as well.
 */
	if ((wp->flags & WEBS_HEAD_REQUEST) == 0 && message && *message) {
		websWrite(wp, T("%s\r\n"), message);
	}
	websDone(wp, code);
}

/******************************************************************************/
/*
 *	Redirect the user to another webs page
 */

void websRedirect(webs_t wp, char_t *url)
{
	char_t	*msgbuf, *urlbuf, *redirectFmt, *hostHdr, *p, *safeUrl;
	int		hostValid = 1;

	a_assert(websValid(wp));
	a_assert(url);

	websStats.redirects++;
	msgbuf = urlbuf = NULL;

	/* Reject CRLF/quote/angle-bracket characters in redirect target */
	if (strpbrk(url, "\r\n\"<>") != NULL) {
		websError(wp, 400, T("Invalid redirect target"));
		return;
	}

	if (gstrstr(url, T("http://")) == NULL) {
		if (*url == '/') {
			url++;
		}

		redirectFmt = T("http://%s/%s");

#ifdef WEBS_SSL_SUPPORT
		if (wp->flags & WEBS_SECURE) {
			redirectFmt = T("https://%s/%s");
		}
#endif
		hostHdr = websGetVar(wp, T("HTTP_HOST"), websHostUrl);
		if (hostHdr == NULL || *hostHdr == '\0') {
			hostValid = 0;
		} else {
			for (p = hostHdr; *p != '\0'; p++) {
				if (!gisalnum(*p) && *p != '.' && *p != ':' && *p != '-') {
					hostValid = 0;
					break;
				}
			}
		}
		if (!hostValid) {
			hostHdr = (websHostUrl && *websHostUrl) ? websHostUrl : websIpaddr;
		}
		fmtAlloc(&urlbuf, WEBS_MAX_URL + 80, redirectFmt, hostHdr, url);
		url = urlbuf ? urlbuf : T("/");
	}

	safeUrl = websSafeUrl(url);
	fmtAlloc(&msgbuf, WEBS_MAX_URL + 80, 
		T("<html><head></head><body>\r\n\
		This document has moved to a new <a href=\"%s\">location</a>.\r\n\
		Please update your documents to reflect the new location.\r\n\
		</body></html>\r\n"), safeUrl ? safeUrl : T("/"));

	websResponse(wp, 302, msgbuf, url);

	bfreeSafe(B_L, safeUrl);
	bfreeSafe(B_L, msgbuf);
	bfreeSafe(B_L, urlbuf);
}


/*
 * websSafeUrl -- utility function to clean up URLs that will be printed by
 * the websError() function, below. To prevent problems with the 'cross-site
 * scripting exploit', where attackers request an URL containing embedded
 * JavaScript code, we replace all '<' and '>' characters with HTML entities
 * so that the user's browser will not interpret the URL as JavaScript.
 */

#define kLt '<'
#define kLessThan T("&lt;")
#define kGt '>'
#define kGreaterThan T("&gt;")




static int charCount(const char_t* str, char_t ch)
{
   int count = 0;
   char_t* p = (char_t*) str;
   
   if (NULL == str)
   {
      return 0;
   }

   while (1)
   {
      p = gstrchr(p, ch);
      if (NULL == p)
      {
         break;
      }
      /*
       * increment the count, and begin looking at the next character
       */
      ++count;
      ++p;
   }
   return count;
}



static char_t* websSafeUrl(const char_t* url)
{

   int ltCount = charCount(url, kLt);
   int gtCount = charCount(url, kGt);
   int safeLen = 0;
   char_t* safeUrl = NULL;
   char_t* src = NULL;
   char_t* dest = NULL;

   if (NULL != url)
   {
      safeLen = gstrlen(url);
      if (ltCount == 0 && gtCount == 0)
      {
         safeUrl = bstrdup(B_L, (char_t*) url);
      }
      else
      {
         safeLen += (ltCount * 4);
         safeLen += (gtCount * 4);

         safeUrl = balloc(B_L, safeLen);
         if (safeUrl != NULL)
         {
            src = (char_t*) url;
            dest = safeUrl;
            while (*src)
            {
               if (*src == kLt)
               {
                  gstrcpy(dest, kLessThan);
                  dest += gstrlen(kLessThan);
               }
               else if (*src == kGt)
               {
                  gstrcpy(dest, kGreaterThan);
                  dest += gstrlen(kGreaterThan);
               }
               else
               {
                  *dest++ = *src;
               }
               ++src;
            }
            /* don't forget to terminate the string...*/
            *dest = '\0';
         }
      }
   }
   return safeUrl;
}


/******************************************************************************/
/*	
 *	Output an error message and cleanup
 */

#ifdef qRichErrorPage
extern int dmfRichError(webs_t wp, int code, char_t* userMsg);
#endif
void websError(webs_t wp, int code, char_t *fmt, ...)
{
	va_list		args;
	char_t		*msg, *userMsg, *buf;
   char_t*     safeUrl = NULL;
   char_t*     safeMsg = NULL;
#ifdef qRichErrorPage
   static int reEntry = 0;
   int errorOk;
#endif

	a_assert(websValid(wp));
	a_assert(fmt);

	websStats.errors++;

   /* remove any dangerous characters in the url, and replace the string in the 
    * wp structure. The webs_t cleanup code will free this memory for us.
    */
   safeUrl = websSafeUrl(wp->url);
   bfreeSafe(B_L, wp->url);
   wp->url = safeUrl;

	va_start(args, fmt);
	userMsg = NULL;
	fmtValloc(&userMsg, WEBS_BUFSIZE, fmt, args);
	va_end(args);
   safeMsg = websSafeUrl(userMsg);
   bfreeSafe(B_L, userMsg);
   userMsg = safeMsg;
   safeMsg  = NULL;



#ifdef qRichErrorPage
   if (!reEntry)
   {
      /* 
       * The dmfRichError function that we're about to call may very well call
       * websError() as part of its work. If that happens, we do NOT want to
       * get into a never-ending recursive call chain. When we get back here
       * in a call from inside dmfRichError(), we check to see if we're
       * already trying to call dmfRichError. If we are, we just revert to the
       * old non-rich behavior and display a black on white error page.
       */

      reEntry = 1;
      errorOk = dmfRichError(wp, code, userMsg);
      reEntry = 0;
      if (errorOk)
      {
         bfreeSafe(B_L, userMsg);
         return;
      }
      /* ...else we need to fall through and execute the simple error page. */
   }
   /* implicit else... */
#endif

	msg = T("<html><head><title>Document Error: %s</title></head>\r\n\
		<body><h2>Access Error: %s</h2>\r\n\
		<p>%s</p></body></html>\r\n");
/*
 *	Ensure we have plenty of room
 */

	buf = NULL;
	fmtAlloc(&buf, WEBS_BUFSIZE, msg, websErrorMsg(code), 
		websErrorMsg(code), userMsg);

	websResponse(wp, code, buf, NULL);
	bfreeSafe(B_L, buf);
	bfreeSafe(B_L, userMsg);
}

/******************************************************************************/
/*
 *	Return the error message for a given code
 */

/*static char_t *websErrorMsg(int code)*/
char_t *websErrorMsg(int code)
{
	websErrorType	*ep;

	for (ep = websErrors; ep->code; ep++) {
		if (code == ep->code) {
			return ep->msg;
		}
	}
	a_assert(0);
	return T("");
}

/******************************************************************************/
/*
 *	Do formatted output to the browser. This is the public ASP and form
 *	write procedure.
 */

int websWrite(webs_t wp, char_t *fmt, ...)
{
	va_list		 vargs;
	char_t		*buf;
	int			 rc;
	
	a_assert(websValid(wp));

	va_start(vargs, fmt);

	buf = NULL;
	rc = 0;

	if (fmtValloc(&buf, WEBS_BUFSIZE, fmt, vargs) >= WEBS_BUFSIZE) {
		trace(0, T("webs: websWrite lost data, buffer overflow\n"));
	}
   
	va_end(vargs);
	a_assert(buf);
	if (buf) {
		rc = websWriteBlock(wp, buf, gstrlen(buf));
		bfree(B_L, buf);
	}
	return rc;
}

/******************************************************************************/
/*
 *	Write a block of data of length "nChars" to the user's browser. Public
 *	write block procedure.  If unicode is turned on this function expects 
 *	buf to be a unicode string and it converts it to ASCII before writing.
 *	See websWriteDataNonBlock to always write binary or ASCII data with no 
 *	unicode conversion.  This returns the number of char_t's processed.
 *	It spins until nChars are flushed to the socket.  For non-blocking
 *	behavior, use websWriteDataNonBlock.
 */

int websWriteBlock(webs_t wp, char_t *buf, int nChars)
{
	int		len, done, retries;
	char	*asciiBuf, *pBuf;

	a_assert(wp);
	a_assert(websValid(wp));
	a_assert(buf);
	a_assert(nChars >= 0);

	done = len = retries = 0;

/*
 *	ballocUniToAsc will convert Unicode to strings to Ascii.  If Unicode is
 *	not turned on then ballocUniToAsc will not do the conversion.
 */
	pBuf = asciiBuf = ballocUniToAsc(buf, nChars);
	if (asciiBuf == NULL) {
		return -1;
	}

	while (nChars > 0) {  
#ifdef WEBS_SSL_SUPPORT
		if (wp->flags & WEBS_SECURE) {
			if ((len = websSSLWrite(wp->wsp, pBuf, nChars)) < 0) {
				bfree(B_L, asciiBuf);
				return -1;
			}
			websSSLFlush(wp->wsp);
		} else {
			if ((len = socketWrite(wp->sid, pBuf, nChars)) < 0) {
				bfree(B_L, asciiBuf);
				return -1;
			}
			socketFlush(wp->sid);
			if (len == 0) {
				if (++retries > 20 || socketSelect(wp->sid, 100) <= 0) {
					bfree(B_L, asciiBuf);
					return -1;
				}
			} else {
				retries = 0;
			}
		}
#else /* ! WEBS_SSL_SUPPORT */
		if ((len = socketWrite(wp->sid, pBuf, nChars)) < 0) {
			bfree(B_L, asciiBuf);
			return -1;
		}
		socketFlush(wp->sid);
		if (len == 0) {
			socket_t *sp = socketPtr(wp->sid);
			int oldMask = sp ? sp->handlerMask : 0;
			int selRc;
			if (sp) {
				sp->handlerMask = SOCKET_WRITABLE;
			}
			selRc = socketSelect(wp->sid, 100);
			if (sp) {
				sp->handlerMask = oldMask;
			}
			if (++retries > 20 || selRc <= 0) {
				bfree(B_L, asciiBuf);
				return -1;
			}
		} else {
			retries = 0;
		}
#endif /* WEBS_SSL_SUPPORT */
		nChars -= len;
		pBuf += len;
		done += len;
	}

	bfree(B_L, asciiBuf);
	return done;
}

/******************************************************************************/
/*
 *	Write a block of data of length "nChars" to the user's browser. Same as
 *	websWriteBlock except that it expects straight ASCII or binary and does no
 *	unicode conversion before writing the data.  If the socket cannot hold all
 *	the data, it will return the number of bytes flushed to the socket before
 *	it would have blocked.  This returns the number of chars processed or -1
 *	if socketWrite fails.
 */

int websWriteDataNonBlock(webs_t wp, char *buf, int nChars)
{
	int r;

	a_assert(wp);
	a_assert(websValid(wp));
	a_assert(buf);
	a_assert(nChars >= 0);

#ifdef WEBS_SSL_SUPPORT
	if (wp->flags & WEBS_SECURE) {
		r = websSSLWrite(wp->wsp, buf, nChars);
		websSSLFlush(wp->wsp);
	} else {
		r = socketWrite(wp->sid, buf, nChars);
		socketFlush(wp->sid);
	}
#else
	r = socketWrite(wp->sid, buf, nChars);
	socketFlush(wp->sid);
#endif

	return r;
}

/******************************************************************************/
/*
 *	Decode a URL (or part thereof). Allows insitu decoding.
 */

void websDecodeUrl(char_t *decoded, char_t *token, int len)
{
	char_t		*ip, *op;
	const char_t	*end;
	int		num, i, c;
	
	a_assert(decoded);
	a_assert(token);

	op = decoded;
	end = token + (len > 0 ? len : 0);
	for (ip = token; ip < end && *ip; ip++, op++) {
		if (*ip == '+') {
			*op = ' ';
		} else if (*ip == '%' && (ip + 2) < end && gisxdigit(ip[1]) && gisxdigit(ip[2])) {

/*
 *			Convert %nn to a single character
 */
			ip++;
			for (i = 0, num = 0; i < 2; i++, ip++) {
				c = tolower(*ip);
				if (c >= 'a' && c <= 'f') {
					num = (num * 16) + 10 + c - 'a';
				} else {
					num = (num * 16) + c - '0';
				}
			}
			if (num == 0) {
				/* Reject %00 NUL-byte injection that truncates C string paths */
				*op = '%';
				ip -= 2;
			} else {
				*op = (char_t) num;
				ip--;
			}

		} else {
			*op = *ip;
		}
	}
	*op = '\0';
}

/******************************************************************************/
#ifdef WEBS_LOG_SUPPORT
/*
 *	Output a log message
 */

static void websLog(webs_t wp, int code)
{
	char_t	*buf;
	char	*abuf;
	int		len;
#define qAnlLog 1
#if (defined(qAnlLog) && !defined(CE))
   time_t timer;
   char_t* newLine = NULL;
   char_t* timeStr = NULL;
#endif
	a_assert(websValid(wp));

	buf = NULL;

#if (defined(qAnlLog) && !defined(CE))
   time(&timer);
   timeStr = ctime(&timer);
   newLine = gstrchr(timeStr, '\n');
   if (newLine)
   {
      *newLine = '\0';
   }
   fmtAlloc(&buf, WEBS_MAX_URL + 80, T("%s\t%s\t%s\tcode = %d\n"), 
      timeStr, wp->ipaddr, wp->url, code);
#else
	fmtAlloc(&buf, WEBS_MAX_URL + 80, T("%d %s %d %d\n"), time(0), 
		wp->url, code, wp->written);
#endif
	len = gstrlen(buf);
	abuf = ballocUniToAsc(buf, len+1);
	write(websLogFd, abuf, len);
	bfreeSafe(B_L, buf);
	bfreeSafe(B_L, abuf);
}

#endif /* WEBS_LOG_SUPPORT */

/******************************************************************************/
/*
 *	Request timeout. The timeout triggers if we have not read any data from
 *	the users browser in the last WEBS_TIMEOUT period. If we have heard from
 *	the browser, simply re-issue the timeout.
 */

void websTimeout(void *arg, int id)
{
	webs_t		wp;
	int			delay, tm;

	wp = (webs_t) arg;
	a_assert(websValid(wp));

	tm = websGetTimeSinceMark(wp) * 1000;
	if (tm >= WEBS_TIMEOUT) {
		websStats.timeouts++;
		emfUnschedCallback(id);

/*
 *		Clear the timeout id
 */
		wp->timeout = -1;
		websDone(wp, 404);
	} else {
		delay = WEBS_TIMEOUT - tm;
		a_assert(delay > 0);
		emfReschedCallback(id, delay);
	}
}

/******************************************************************************/
/*
 *	Called when the request is done.
 */

void websDone(webs_t wp, int code)
{
	a_assert(websValid(wp));

/*
 * 	Disable socket handler in case keep alive set.
 */
	socketDeleteHandler(wp->sid);

	if (code != 200) {
		wp->flags &= ~WEBS_KEEP_ALIVE;
	}

#ifdef WEBS_PROXY_SUPPORT
	if (! (wp->flags & WEBS_LOCAL_PAGE)) {
		websStats.activeNetRequests--;
	}
#endif

#ifdef WEBS_LOG_SUPPORT
	if (! (wp->flags & WEBS_REQUEST_DONE)) {
		websLog(wp, code);
	}
#endif

/*
 *	Close any opened document by a handler
 */
	websPageClose(wp);

/*
 *	Exit if secure.
 */
#ifdef WEBS_SSL_SUPPORT
	if (wp->flags & WEBS_SECURE) {
		websTimeoutCancel(wp);
		websSSLFlush(wp->wsp);
		socketCloseConnection(wp->sid);
		websFree(wp);
		return;
	}
#endif

/*
 *	If using Keep Alive (HTTP/1.1) we keep the socket open for a period
 *	while waiting for another request on the socket. 
 */
	if ((wp->flags & WEBS_KEEP_ALIVE) && socketFlush(wp->sid) == 0) {
		bfreeSafe(B_L, wp->url);          wp->url = NULL;
		bfreeSafe(B_L, wp->query);        wp->query = NULL;
		bfreeSafe(B_L, wp->host);         wp->host = NULL;
		bfreeSafe(B_L, wp->path);         wp->path = NULL;
		bfreeSafe(B_L, wp->protocol);     wp->protocol = NULL;
		bfreeSafe(B_L, wp->protoVersion); wp->protoVersion = NULL;
		bfreeSafe(B_L, wp->userName);     wp->userName = NULL;
		bfreeSafe(B_L, wp->password);     wp->password = NULL;
		wp->flags &= ~(WEBS_POST_REQUEST | WEBS_HEAD_REQUEST | WEBS_CGI_REQUEST |
		               WEBS_HEADER_DONE | WEBS_AUTH_BASIC | WEBS_AUTH_DIGEST |
		               WEBS_ASP | WEBS_LOCAL_REQUEST);
		wp->state = WEBS_BEGIN;
		wp->flags |= WEBS_REQUEST_DONE;
		if (wp->header.buf) {
			ringqFlush(&wp->header);
		}
		socketCreateHandler(wp->sid, SOCKET_READABLE, websSocketEvent,
			(int) wp);
		websTimeoutCancel(wp);
		wp->timeout = emfSchedCallback(WEBS_TIMEOUT, websTimeout,
			(void *) wp);
		return;
	}
	websTimeoutCancel(wp);
	/* Keep socket non-blocking during flush to prevent hangs on client disconnect */
	socketFlush(wp->sid);
	socketCloseConnection(wp->sid);
	websFree(wp);
}

/******************************************************************************/
/*
 *	Allocate a new webs structure
 */

int websAlloc(int sid)
{
	webs_t		wp;
	int			wid;

/*
 *	Allocate a new handle for this connection
 */
	if ((wid = hAllocEntry((void***) &webs, &websMax,
			sizeof(struct websRec))) < 0) {
		return -1;
	}
	wp = webs[wid];

	wp->wid = wid;
	wp->sid = sid;
	wp->state = WEBS_BEGIN;
	wp->docfd = -1;
	wp->timeout = -1;
	wp->dir = NULL;
	wp->authType = NULL;
	wp->protocol = NULL;
	wp->protoVersion = NULL;
	wp->password = NULL;
	wp->userName = NULL;
#ifdef DIGEST_ACCESS_SUPPORT
	wp->realm = NULL;
	wp->nonce = NULL;
	wp->digest = NULL;
	wp->uri = NULL;
	wp->opaque = NULL;
	wp->nc = NULL;
	wp->cnonce = NULL;
	wp->qop = NULL;
#endif
#ifdef WEBS_SSL_SUPPORT
	wp->wsp = NULL;
#endif

    /* LohCT: Initialize to NULL */
    wp->multiPartBoundary = NULL;

	if (ringqOpen(&wp->header, WEBS_HEADER_BUFINC, WEBS_MAX_HEADER) < 0) {
		hFree((void***) &webs, wid);
		bfree(B_L, wp);
		return -1;
	}

/*
 *	Create storage for the CGI variables. We supply the symbol tables for
 *	both the CGI variables and for the global functions. The function table
 *	is common to all webs instances (ie. all browsers)
 */
	wp->cgiVars = symOpen(127);
	if (wp->cgiVars < 0) {
		ringqClose(&wp->header);
		hFree((void***) &webs, wid);
		bfree(B_L, wp);
		return -1;
	}

	return wid;
}

/******************************************************************************/
/*
 *	Free a webs structure
 */

void websFree(webs_t wp)
{
	a_assert(websValid(wp));

	if (wp->path)
		bfree(B_L, wp->path);
	if (wp->url)
		bfree(B_L, wp->url);
	if (wp->host)
		bfree(B_L, wp->host);
	if (wp->lpath)
		bfree(B_L, wp->lpath);
	if (wp->query)
		bfree(B_L, wp->query);
    if (wp->postData) {
        if (wp->flags & WEBS_SYS_MALLOC_POST) {
            free(wp->postData);
        } else {
            bfree(B_L, wp->postData);
        }
        wp->postData = NULL;
    }
	if (wp->decodedQuery)
		bfree(B_L, wp->decodedQuery);
	if (wp->authType)
		bfree(B_L, wp->authType);
	if (wp->password)
		bfree(B_L, wp->password);
	if (wp->userName)
		bfree(B_L, wp->userName);
	if (wp->cookie)
		bfree(B_L, wp->cookie);
	if (wp->userAgent)
		bfree(B_L, wp->userAgent);
	if (wp->dir)
		bfree(B_L, wp->dir);
	if (wp->protocol)
		bfree(B_L, wp->protocol);
	if (wp->protoVersion)
		bfree(B_L, wp->protoVersion);
	if (wp->cgiStdin) {
		gunlink(wp->cgiStdin);
		bfree(B_L, wp->cgiStdin);
		wp->cgiStdin = NULL;
	}
    if (wp->multiPartBoundary)
		bfree(B_L, wp->multiPartBoundary);


#ifdef DIGEST_ACCESS_SUPPORT
	if (wp->realm)
		bfree(B_L, wp->realm);
	if (wp->uri)
		bfree(B_L, wp->uri);
	if (wp->digest)
		bfree(B_L, wp->digest);
	if (wp->opaque)
		bfree(B_L, wp->opaque);
	if (wp->nonce)
		bfree(B_L, wp->nonce);
	if (wp->nc)
		bfree(B_L, wp->nc);
	if (wp->cnonce)
		bfree(B_L, wp->cnonce);
	if (wp->qop)
		bfree(B_L, wp->qop);
#endif
#ifdef WEBS_SSL_SUPPORT
	websSSLFree(wp->wsp);
#endif
	symClose(wp->cgiVars);

	if (wp->header.buf) {
		ringqClose(&wp->header);
	}

	websMax = hFree((void***) &webs, wp->wid);
	bfree(B_L, wp);
	a_assert(websMax >= 0);
}

/******************************************************************************/
/*
 *	Return the server address
 */

char_t *websGetHost()
{
	return websHost;
}

/******************************************************************************/
/*
 *	Return the the url to access the server. (ip address)
 */

char_t *websGetIpaddrUrl()
{
	return websIpaddrUrl;
}

/******************************************************************************/
/*
 *	Return the server address
 */

char_t *websGetHostUrl()
{
	return websHostUrl;
}

/******************************************************************************/
/*
 *	Return the listen port
 */

int websGetPort()
{
	return websPort;
}

/******************************************************************************/
/*
 *	Get the number of bytes to write
 */

int websGetRequestBytes(webs_t wp)
{
	a_assert(websValid(wp));

	return wp->numbytes;
}

/******************************************************************************/
/*
 *	Get the directory for this request
 */

char_t *websGetRequestDir(webs_t wp)
{
	a_assert(websValid(wp));

	if (wp->dir == NULL) {
		return T("");
	}

	return wp->dir;
}

/******************************************************************************/
/*
 *	Get the flags for this request
 */

int websGetRequestFlags(webs_t wp)
{
	a_assert(websValid(wp));

	return wp->flags;
}

/******************************************************************************/
/*
 *	Return the IP address
 */

char_t *websGetRequestIpaddr(webs_t wp)
{
	a_assert(websValid(wp));

	return wp->ipaddr;
}

/******************************************************************************/
/*
 *	Set the local path for the request
 */

char_t *websGetRequestLpath(webs_t wp)
{
	a_assert(websValid(wp));

#ifdef WEBS_PAGE_ROM
	return wp->path;
#else
	return wp->lpath;
#endif
}

/******************************************************************************/
/*
 *	Get the path for this request
 */

char_t *websGetRequestPath(webs_t wp)
{
	a_assert(websValid(wp));

	if (wp->path == NULL) {
		return T("");
	}

	return wp->path;
}

/******************************************************************************/
/*
 *	Return the password
 */

char_t *websGetRequestPassword(webs_t wp)
{
	a_assert(websValid(wp));

	return wp->password;
}

/******************************************************************************/
/*
 *	Return the request type
 */

char_t *websGetRequestType(webs_t wp)
{
	a_assert(websValid(wp));

	return wp->type;
}

/******************************************************************************/
/*
 *	Return the username
 */

char_t *websGetRequestUserName(webs_t wp)
{
	a_assert(websValid(wp));

	return wp->userName;
}

/******************************************************************************/
/*
 *	Get the number of bytes written
 */

int websGetRequestWritten(webs_t wp)
{
	a_assert(websValid(wp));

	return wp->written;
}

/******************************************************************************/
/*
 *	Set the hostname
 */

void websSetHost(char_t *host)
{
	gstrncpy(websHost, host, TSZ(websHost) - 1);
	websHost[TSZ(websHost) - 1] = '\0';
}

/******************************************************************************/
/*
 *	Set the host URL
 */

void websSetHostUrl(char_t *url)
{
	a_assert(url && *url);

	bfreeSafe(B_L, websHostUrl);
	websHostUrl = gstrdup(B_L, url);
}

/******************************************************************************/
/*
 *	Set the IP address
 */

void websSetIpaddr(char_t *ipaddr)
{
	a_assert(ipaddr && *ipaddr);

	gstrncpy(websIpaddr, ipaddr, TSZ(websIpaddr) - 1);
	websIpaddr[TSZ(websIpaddr) - 1] = '\0';
}

/******************************************************************************/
/*
 *	Set the number of bytes to write
 */

void websSetRequestBytes(webs_t wp, int bytes)
{
	a_assert(websValid(wp));
	a_assert(bytes >= 0);

	wp->numbytes = bytes;
}

/******************************************************************************/
/*
 *	Set the flags for this request
 */

void websSetRequestFlags(webs_t wp, int flags)
{
	a_assert(websValid(wp));

	wp->flags = flags;
}

/******************************************************************************/
/*
 *	Set the local path for the request
 */

void websSetRequestLpath(webs_t wp, char_t *lpath)
{
	a_assert(websValid(wp));
	a_assert(lpath && *lpath);

	if (wp->lpath) {
		bfree(B_L, wp->lpath);
	}
	wp->lpath = bstrdup(B_L, lpath);
	websSetVar(wp, T("PATH_TRANSLATED"), wp->lpath);
}

/******************************************************************************/
/*
 *	Update the URL path and the directory containing the web page
 */

void websSetRequestPath(webs_t wp, char_t *dir, char_t *path)
{
	char_t	*tmp;

	a_assert(websValid(wp));

	if (dir) { 
		tmp = wp->dir;
		wp->dir = bstrdup(B_L, dir);
		if (tmp) {
			bfree(B_L, tmp);
		}
	}
	if (path) {
		tmp = wp->path;
		wp->path = bstrdup(B_L, path);
		websSetVar(wp, T("PATH_INFO"), wp->path);
		if (tmp) {
			bfree(B_L, tmp);
		}
	}
}

/******************************************************************************/
/*
 *	Set the Write handler for this socket
 */

void websSetRequestSocketHandler(webs_t wp, int mask, void (*fn)(webs_t wp))
{
	a_assert(websValid(wp));

	wp->writeSocket = fn;
	socketCreateHandler(wp->sid, SOCKET_WRITABLE, websSocketEvent, (int) wp);
}

/******************************************************************************/
/*
 *	Set the number of bytes written
 */

void websSetRequestWritten(webs_t wp, int written)
{
	a_assert(websValid(wp));

	wp->written = written;
}

/******************************************************************************/
/*
 *	Reurn true if the webs handle is valid
 */

int websValid(webs_t wp)
{
	int		wid;

	for (wid = 0; wid < websMax; wid++) {
		if (wp == webs[wid]) {
			return 1;
		}
	}
	return 0;
}

/******************************************************************************/
/*
 *	Build an ASCII time string.  If sbuf is NULL we use the current time,
 *	else we use the last modified time of sbuf;
 */

char_t *websGetDateString(websStatType *sbuf)
{
	char_t*	cp, *r;
	time_t	now;

	if (sbuf == NULL) {
		time(&now);
	} else {
		now = sbuf->mtime;
	}
	if ((cp = gctime(&now)) != NULL) {
		cp[gstrlen(cp) - 1] = '\0';
		r = bstrdup(B_L, cp);
		return r;
	}
	return NULL;
}

/******************************************************************************/
/*
 *	Mark time. Set a timestamp so that, later, we can return the number of
 *	seconds since we made the mark. Note that the mark my not be a
 *	"real" time, but rather a relative marker.
 */

void websSetTimeMark(webs_t wp)
{
	extern long websReadMonotonicSec(void);
	wp->timestamp = (time_t)websReadMonotonicSec();
}

/******************************************************************************/
/*
 *	Get the number of seconds since the last mark.
 */

static int websGetTimeSinceMark(webs_t wp)
{
	extern long websReadMonotonicSec(void);
	long diff = websReadMonotonicSec() - (long)wp->timestamp;
	if (diff < 0) {
		return 0;
	}
	if (diff > 2000000L) {
		return 2000000;
	}
	return (int)diff;
}

/******************************************************************************/
/*
 *	Extract from the wp->query field the content of the uploaded file.
 *	This function is called when the wp->query field contains uploaded
 *	file content in a multipart/form-data format.
 */


static void extractUploadedFileContent(webs_t wp)
{
    char_t* part = wp->postData;
    char_t* endPart = wp->postData;
    char_t* endLine;
    int lineLen;
    char_t buf[MAX_LINE];
    int len;
    int firstUploadFile;
    if (wp->FileContentLen < 0)
        return;
	if (wp->multiPartBoundary == NULL) {
		/*
		* content-type is multipart but there are no
		* actually multiple parts. This happens, for example,
		* when the java applet writes to the url.
		* In this case just return the query as is.
		*/
        if (wp->postData == NULL) {
            return;
        } else {
            if (wp->query) {
                if (wp->query[0]) {
/*
 *                  Special case where the POST request also had query data
 *                  specified in the URL, ie. url?query_data. In this case
 *                  the URL query data is separated by a '&' from the posted
 *                  query data.
 */
                    len = gstrlen(wp->query);
                    {
                        char_t *tmpQ = brealloc(B_L, wp->query, (len + wp->lenPostData + 2) * sizeof(char_t));
                        if (tmpQ) {
                            wp->query = tmpQ;
                            wp->query[len++] = '&';
                            memcpy(&wp->query[len], wp->postData, wp->lenPostData);
                            wp->query[len + wp->lenPostData] = '\0';
                        }
                    }
                } else {
                    len = gstrlen(wp->query);
                    {
                        char_t *tmpQ = brealloc(B_L, wp->query, (len + wp->lenPostData + 1) * sizeof(char_t));
                        if (tmpQ) {
                            wp->query = tmpQ;
                            memcpy(&wp->query[len], wp->postData, wp->lenPostData);
                            wp->query[len + wp->lenPostData] = '\0';
                        }
                    }
                }
            } else {
                wp->query = balloc(B_L, wp->lenPostData + 1);
                if (wp->query) {
                    memcpy(wp->query, wp->postData, wp->lenPostData);
                    wp->query[wp->lenPostData] = '\0';
                }    /* if (wp->query) */
            }
            return;
        }
    }    /* if (wp->multiPartBoundary == NULL) */

    firstUploadFile = FALSE;
    while ((endPart != NULL) && ((part = gstrstr(endPart, wp->multiPartBoundary)) != NULL)) {
		part = gstrchr(part, '\n');
        if (part == NULL) {
            endPart = part;
        } else {
            part++;

            /* supposed to be the Content-Disposition line */
            if (gstrstr(part, "Content-Disposition") == NULL) {
                endPart = part;
            } else {
                endLine = gstrchr(part, '\n');
                if (endLine != NULL) {
                    int endOfHeader = 0;

                    lineLen = (int)endLine - (int)part;
                    lineLen = (lineLen < MAX_LINE) ? lineLen : (MAX_LINE-1);
                    gstrncpy(buf, part, lineLen);
                    buf[lineLen] = 0;

                    while (!endOfHeader) {
                        /*
                         * look for the next empty line that separates
                         * between the header and the body of the part
                         */
                        part = gstrchr(part, '\n');
                        if (part == NULL) {
                            break;
                        } else {
                            part++;
                            if (part >= wp->postData + wp->lenPostData) {
                                break;
                            }
                            if ((*part) == '\n') {
                                part +=1;
                                endOfHeader = 1;
                            } else if ((part + 1) < (wp->postData + wp->lenPostData) &&
                                       ((*part) == '\r') && ((*(part+1)) == '\n')) {
                                part += 2;
                                endOfHeader = 1;
                            }
                        }
                    }    /* while (!endOfHeader) */

                    if (endOfHeader) {
                        char *      tmpStartStr = NULL;
                        char *      tmpEndStr = NULL;
                        char        tmpNameStr[MAX_LINE];
                        int         tmpValLenByte = 0;

                        tmpNameStr[0] = '\0';
                        endPart = xmemstr(part, wp->multiPartBoundary, (wp->lenPostData - ((int)part - (int)wp->postData)));
                        if (endPart != NULL) {
                            if ((tmpStartStr = gstrstr(buf, "filename=")) != NULL) {
                                /* this the uploaded file part */
                                if (!firstUploadFile) {
                                    firstUploadFile = TRUE;
                                    if (tmpStartStr[9] == '\"' && (tmpEndStr = gstrchr(&tmpStartStr[10], '\"')) != NULL) {
                                        if ((tmpValLenByte = ((int)tmpEndStr - (int)&tmpStartStr[10])) > 0) {
                                            int maxFnLen = MAX_LINE - 10; /* "filename=" (9) + NUL (1) */
                                            if (tmpValLenByte > maxFnLen) {
                                                tmpValLenByte = maxFnLen;
                                            }
                                            gstrcpy(tmpNameStr, "filename=");
                                            gstrncat(tmpNameStr, &tmpStartStr[10], tmpValLenByte);
                                        }
                                    }    /* if ((tmpEndStr = gstrchr(&tmpStartStr[10], '\"')) != NULL) */
                                    if (endPart <= part) {
                                        continue;
                                    }
                                    {
                                        int trimLen = 0;
                                        if (endPart - part >= 2 && endPart[-2] == '\r' && endPart[-1] == '\n') {
                                            trimLen = 2;
                                        } else if (endPart - part >= 1 && endPart[-1] == '\n') {
                                            trimLen = 1;
                                        }
                                        wp->FileContentLen = (int)(endPart - part) - trimLen;
                                        if (wp->FileContentLen <= 0) {
                                            wp->FileContentLen = 0;
                                            wp->FileContent = NULL;
                                            continue;
                                        }
                                        wp->FileContent = part;
                                    }
                                }
                            } else if ((tmpStartStr = gstrstr(buf, "form-data; name=")) != NULL) {
                                /* this the parameter part */
                                if (tmpStartStr[16] == '\"' && (tmpEndStr = gstrchr(&tmpStartStr[17], '\"')) != NULL) {
                                    if ((tmpValLenByte = ((int)tmpEndStr - (int)&tmpStartStr[17])) > 0) {
                                        int rem;
                                        if (tmpValLenByte > MAX_LINE - 2) {
                                            tmpValLenByte = MAX_LINE - 2; /* leave room for '=' and NUL */
                                        }
                                        gstrncpy(tmpNameStr, &tmpStartStr[17], tmpValLenByte);
                                        tmpNameStr[tmpValLenByte] = '\0';
                                        gstrcat(tmpNameStr, "=");
                                        rem = MAX_LINE - (int)strlen(tmpNameStr) - 1;
                                        if (rem > 0 && endPart > part + 2 && (tmpValLenByte = ((int)endPart - (int)part - 2)) > 0) {
                                            if (tmpValLenByte > rem) {
                                                tmpValLenByte = rem;
                                            }
                                            gstrncat(tmpNameStr, part, tmpValLenByte);
                                        }
                                    }    /* if ((tmpValLenByte = ((int)tmpEndStr - (int)&tmpStartStr[17])) > 0) */
                                }    /* if ((tmpEndStr = gstrchr(&tmpStartStr[17], '\"')) != NULL) */
                            } else {
                                /* this is not the uploaded file part or parameter part */
                                continue;
                            }    /* if (gstrstr(buf, "filename=") != NULL) */

                            if (tmpNameStr[0] != '\0') {
                                if (wp->query) {
                                    if (wp->query[0]) {
/*
 *                                      Special case where the POST request also had query data
 *                                      specified in the URL, ie. url?query_data. In this case
 *                                      the URL query data is separated by a '&' from the posted
 *                                      query data.
 */
                                        len = gstrlen(wp->query);
                                        {
                                            char_t *tmpQ = brealloc(B_L, wp->query, (len + gstrlen(tmpNameStr) + 2) * sizeof(char_t));
                                            if (tmpQ) {
                                                wp->query = tmpQ;
                                                wp->query[len++] = '&';
                                                memcpy(&wp->query[len], tmpNameStr, gstrlen(tmpNameStr));
                                                wp->query[len + gstrlen(tmpNameStr)] = '\0';
                                            }
                                        }
                                    } else {
                                        len = gstrlen(wp->query);
                                        {
                                            char_t *tmpQ = brealloc(B_L, wp->query, (len + gstrlen(tmpNameStr) + 1) * sizeof(char_t));
                                            if (tmpQ) {
                                                wp->query = tmpQ;
                                                memcpy(&wp->query[len], tmpNameStr, gstrlen(tmpNameStr));
                                                wp->query[len + gstrlen(tmpNameStr)] = '\0';
                                            }
                                        }
                                    }
                                } else {
                                    wp->query = balloc(B_L, gstrlen(tmpNameStr) + 1);
                                    if (wp->query) {
                                        memcpy(wp->query, tmpNameStr, gstrlen(tmpNameStr));
                                        wp->query[gstrlen(tmpNameStr)] = '\0';
                                    }
                                }    /* if (wp->query) */
                            }    /* if (tmpNameStr[0] != '\0') */
                        }    /* if (endPart != NULL) */
                    } else {
                        endPart = part;
                    }
                } else {
                    break;
                }
            }    /* if (gstrstr(part, "Content-Disposition") == NULL) */
        }    /* if (part == NULL) */
    }    /* while ((endPart != NULL) && ((part = gstrstr(endPart, wp->multiPartBoundary)) != NULL)) */
	return;
}
/******************************************************************************/
/*
 *	Store the new realm name
 */

void websSetRealm(char_t *realmName)
{
	a_assert(realmName);

	gstrncpy(websRealm, realmName, TSZ(websRealm) - 1);
	websRealm[TSZ(websRealm) - 1] = '\0';
}

/******************************************************************************/
/*
 *	Return the realm name (used for authorization)
 */

char_t *websGetRealm()
{
	return websRealm;
}


#ifdef WEBS_IF_MODIFIED_SUPPORT
/******************************************************************************/
/*	
 *	These functions are intended to closely mirror the syntax for HTTP-date 
 *	from RFC 2616 (HTTP/1.1 spec).  This code was submitted by Pete Bergstrom.
 */

/*	
 *	RFC1123Date	= wkday "," SP date1 SP time SP "GMT"
 *	RFC850Date	= weekday "," SP date2 SP time SP "GMT"
 *	ASCTimeDate	= wkday SP date3 SP time SP 4DIGIT
 *
 *	Each of these functions tries to parse the value and update the index to 
 *	the point it leaves off parsing.
 */

typedef enum { JAN, FEB, MAR, APR, MAY, JUN, JUL, AUG, SEP, OCT, NOV, DEC } MonthEnumeration;
typedef enum { SUN, MON, TUE, WED, THU, FRI, SAT } WeekdayEnumeration;

/******************************************************************************/
/*	
 *	Parse an N-digit value
 */

static int parseNDIGIT(char_t *buf, int digits, int *index) 
{
	int tmpIndex, returnValue;

	returnValue = 0;

	for (tmpIndex = *index; tmpIndex < *index+digits; tmpIndex++) {
		if (gisdigit(buf[tmpIndex])) {
			returnValue = returnValue * 10 + (buf[tmpIndex] - T('0'));
		}
	}
	*index = tmpIndex;
	
	return returnValue;
}

/******************************************************************************/
/*
 *	Return an index into the month array
 */

static int parseMonth(char_t *buf, int *index) 
{
/*	
 *	"Jan" | "Feb" | "Mar" | "Apr" | "May" | "Jun" | 
 *	"Jul" | "Aug" | "Sep" | "Oct" | "Nov" | "Dec"
 */
	int tmpIndex, returnValue;

	returnValue = -1;
	tmpIndex = *index;

	switch (buf[tmpIndex]) {
		case 'A':
			switch (buf[tmpIndex+1]) {
				case 'p':
					returnValue = APR;
					break;
				case 'u':
					returnValue = AUG;
					break;
			}
			break;
		case 'D':
			returnValue = DEC;
			break;
		case 'F':
			returnValue = FEB;
			break;
		case 'J':
			switch (buf[tmpIndex+1]) {
				case 'a':
					returnValue = JAN;
					break;
				case 'u':
					switch (buf[tmpIndex+2]) {
						case 'l':
							returnValue = JUL;
							break;
						case 'n':
							returnValue = JUN;
							break;
					}
					break;
			}
			break;
		case 'M':
			switch (buf[tmpIndex+1]) {
				case 'a':
					switch (buf[tmpIndex+2]) {
						case 'r':
							returnValue = MAR;
							break;
						case 'y':
							returnValue = MAY;
							break;
					}
					break;
			}
			break;
		case 'N':
			returnValue = NOV;
			break;
		case 'O':
			returnValue = OCT;
			break;
		case 'S':
			returnValue = SEP;
			break;
	}

	if (returnValue >= 0) {
		*index += 3;
	}

	return returnValue;
}

/******************************************************************************/
/* 
 *	Parse a year value (either 2 or 4 digits)
 */

static int parseYear(char_t *buf, int *index) 
{
	int tmpIndex, returnValue;

	tmpIndex = *index;
	returnValue = parseNDIGIT(buf, 4, &tmpIndex);

	if (returnValue >= 0) {
		*index = tmpIndex;
	} else {
		returnValue = parseNDIGIT(buf, 2, &tmpIndex);
		if (returnValue >= 0) {
/*
 *			Assume that any year earlier than the start of the 
 *			epoch for time_t (1970) specifies 20xx
 */
			if (returnValue < 70) {
				returnValue += 2000;
			} else {
				returnValue += 1900;
			}

			*index = tmpIndex;
		}
	}

	return returnValue;
}

/******************************************************************************/
/* 
 *	The formulas used to build these functions are from "Calendrical Calculations", 
 *	by Nachum Dershowitz, Edward M. Reingold, Cambridge University Press, 1997.
 */

#include <math.h>

const int GregorianEpoch = 1;

/******************************************************************************/
/*
 *  Determine if year is a leap year
 */

int GregorianLeapYearP(long year) 
{
	int		result;
	long	tmp;
	
	tmp = year % 400;

	if ((year % 4 == 0) &&
		(tmp != 100) &&
		(tmp != 200) &&
		(tmp != 300)) {
		result = TRUE;
	} else {
		result = FALSE;
	}

	return result;
}

/******************************************************************************/
/*
 *  Return the fixed date from the gregorian date
 */

long FixedFromGregorian(long month, long day, long year) 
{
	long fixedDate;

	fixedDate = (long)(GregorianEpoch - 1 + 365 * (year - 1) + 
		floor((year - 1) / 4.0) -
		floor((double)(year - 1) / 100.0) + 
		floor((double)(year - 1) / 400.0) + 
		floor((367.0 * ((double)month) - 362.0) / 12.0));

	if (month <= 2) {
		fixedDate += 0;
	} else if (TRUE == GregorianLeapYearP(year)) {
		fixedDate += -1;
	} else {
		fixedDate += -2;
	}

	fixedDate += day;

	return fixedDate;
}

/******************************************************************************/
/*
 *  Return the gregorian year from a fixed date
 */

long GregorianYearFromFixed(long fixedDate) 
{
	long result, d0, n400, d1, n100, d2, n4, d3, n1, d4, year;

	d0 =	fixedDate - GregorianEpoch;
	n400 =	(long)(floor((double)d0 / (double)146097));
	d1 =	d0 % 146097;
	n100 =	(long)(floor((double)d1 / (double)36524));
	d2 =	d1 % 36524;
	n4 =	(long)(floor((double)d2 / (double)1461));
	d3 =	d2 % 1461;
	n1 =	(long)(floor((double)d3 / (double)365));
	d4 =	(d3 % 365) + 1;
	year =	400 * n400 + 100 * n100 + 4 * n4 + n1;

	if ((n100 == 4) || (n1 == 4)) {
		result = year;
	} else {
		result = year + 1;
	}

	return result;
}

/******************************************************************************/
/* 
 *	Returns the Gregorian date from a fixed date
 *	(not needed for this use, but included for completeness
 */

#if 0
GregorianFromFixed(long fixedDate, long *month, long *day, long *year) 
{
	long priorDays, correction;

	*year =			GregorianYearFromFixed(fixedDate);
	priorDays =		fixedDate - FixedFromGregorian(1, 1, *year);

	if (fixedDate < FixedFromGregorian(3,1,*year)) {
		correction = 0;
	} else if (true == GregorianLeapYearP(*year)) {
		correction = 1;
	} else {
		correction = 2;
	}

	*month = (long)(floor((12.0 * (double)(priorDays + correction) + 373.0) / 367.0));
	*day = fixedDate - FixedFromGregorian(*month, 1, *year);
}
#endif

/******************************************************************************/
/* 
 *	Returns the difference between two Gregorian dates
 */

long GregorianDateDifference(	long month1, long day1, long year1,
								long month2, long day2, long year2) 
{
	return FixedFromGregorian(month2, day2, year2) - 
		FixedFromGregorian(month1, day1, year1);
}


/******************************************************************************/
/*
 *	Return the number of seconds into the current day
 */

#define SECONDS_PER_DAY 24*60*60

static int parseTime(char_t *buf, int *index) 
{
/*	
 *	Format of buf is - 2DIGIT ":" 2DIGIT ":" 2DIGIT
 */
	int returnValue, tmpIndex, hourValue, minuteValue, secondValue;

	hourValue = minuteValue = secondValue = -1;
	returnValue = -1;
	tmpIndex = *index;

	hourValue = parseNDIGIT(buf, 2, &tmpIndex);

	if (hourValue >= 0) {
		tmpIndex++;
		minuteValue = parseNDIGIT(buf, 2, &tmpIndex);
		if (minuteValue >= 0) {
			tmpIndex++;
			secondValue = parseNDIGIT(buf, 2, &tmpIndex);
		}
	}

	if ((hourValue >= 0) &&
		(minuteValue >= 0) &&
		(secondValue >= 0)) {
		returnValue = (((hourValue * 60) + minuteValue) * 60) + secondValue;
		*index = tmpIndex;
	}

	return returnValue;
}

/******************************************************************************/
/*
 *	Return the equivalent of time() given a gregorian date
 */

static time_t dateToTimet(int year, int month, int day) 
{
	long dayDifference;

     /* 
      * Bug fix by Jeff Reeder (Jun 14, 2002): The 'month' parameter is 
      * numbered from  0 (Jan == 0), but FixedFromGregorian() takes 
      * months numbered from 1 (January == 1). We need to add 1 
      * to the month 
      */
	dayDifference = FixedFromGregorian(month + 1, day, year) - 
		FixedFromGregorian(1, 1, 1970);

	return dayDifference * SECONDS_PER_DAY;
}

/******************************************************************************/
/*
 *	Return the number of seconds between Jan 1, 1970 and the parsed date
 *	(corresponds to documentation for time() function)
 */

static time_t parseDate1or2(char_t *buf, int *index) 
{
/*	
 *	Format of buf is either
 *	2DIGIT SP month SP 4DIGIT
 *	or
 *	2DIGIT "-" month "-" 2DIGIT
 */
	int		dayValue, monthValue, yearValue, tmpIndex;
	time_t	returnValue;

	returnValue = (time_t) -1;
	tmpIndex = *index;

	dayValue = monthValue = yearValue = -1;

	if (buf[tmpIndex] == T(',')) {
/* 
 *		Skip over the ", " 
 */
		tmpIndex += 2; 

		dayValue = parseNDIGIT(buf, 2, &tmpIndex);
		if (dayValue >= 0) {
/*
 *			Skip over the space or hyphen
 */
			tmpIndex++; 
			monthValue = parseMonth(buf, &tmpIndex);
			if (monthValue >= 0) {
/*
 *				Skip over the space or hyphen
 */
				tmpIndex++; 
				yearValue = parseYear(buf, &tmpIndex);
			}
		}

		if ((dayValue >= 0) &&
			(monthValue >= 0) &&
			(yearValue >= 0)) {
			if (yearValue < 1970) {
/*				
 *				Allow for Microsoft IE's year 1601 dates 
 */
				returnValue = 0; 
			} else {
				returnValue = dateToTimet(yearValue, monthValue, dayValue);
			}
			*index = tmpIndex;
		}
	}
	
	return returnValue;
}

/******************************************************************************/
/*
 *	Return the number of seconds between Jan 1, 1970 and the parsed date
 */

static time_t parseDate3Time(char_t *buf, int *index) 
{
/*
 *	Format of buf is month SP ( 2DIGIT | ( SP 1DIGIT ))
 */
	int		dayValue, monthValue, yearValue, timeValue, tmpIndex;
	time_t	returnValue;

	returnValue = (time_t) -1;
	tmpIndex = *index;

	dayValue = monthValue = yearValue = timeValue = -1;

	monthValue = parseMonth(buf, &tmpIndex);
	if (monthValue >= 0) {
/*		
 *		Skip over the space 
 */
		tmpIndex++; 
		if (buf[tmpIndex] == T(' ')) {
/*
 *			Skip over this space too 
 */
			tmpIndex++; 
			dayValue = parseNDIGIT(buf, 1, &tmpIndex);
		} else {
			dayValue = parseNDIGIT(buf, 2, &tmpIndex);
		}
/*		
 *		Now get the time and time SP 4DIGIT
 */
		timeValue = parseTime(buf, &tmpIndex);
		if (timeValue >= 0) {
/*			
 *			Now grab the 4DIGIT year value
 */
			yearValue = parseYear(buf, &tmpIndex);
		}
	}

	if ((dayValue >= 0) &&
		(monthValue >= 0) &&
		(yearValue >= 0)) {
		returnValue = dateToTimet(yearValue, monthValue, dayValue);
		returnValue += timeValue;
		*index = tmpIndex;
	}
	
	return returnValue;
}


/******************************************************************************/
/*
 *	Although this looks like a trivial function, I found I was replicating the implementation
 *	seven times in the parseWeekday function. In the interests of minimizing code size
 *	and redundancy, it is broken out into a separate function. The cost of an extra 
 *	function call I can live with given that it should only be called once per HTTP request.
 */

static int bufferIndexIncrementGivenNTest(char_t *buf, int testIndex, char_t testChar, 
										  int foundIncrement, int notfoundIncrement) 
{
	if (buf[testIndex] == testChar) {
		return foundIncrement;
	}

	return notfoundIncrement;
}

/******************************************************************************/
/*
 *	Return an index into a logical weekday array
 */

static int parseWeekday(char_t *buf, int *index) 
{
/*	
 *	Format of buf is either
 *	"Mon" | "Tue" | "Wed" | "Thu" | "Fri" | "Sat" | "Sun"
 *	or
 *	"Monday" | "Tuesday" | "Wednesday" | "Thursday" | "Friday" | "Saturday" | "Sunday"
 */
	int tmpIndex, returnValue;

	returnValue = -1;
	tmpIndex = *index;

	switch (buf[tmpIndex]) {
		case 'F':
			returnValue = FRI;
			*index += bufferIndexIncrementGivenNTest(buf, tmpIndex+3, 'd', sizeof("Friday"), 3);
			break;
		case 'M':
			returnValue = MON;
			*index += bufferIndexIncrementGivenNTest(buf, tmpIndex+3, 'd', sizeof("Monday"), 3);
			break;
		case 'S':
			switch (buf[tmpIndex+1]) {
				case 'a':
					returnValue = SAT;
					*index += bufferIndexIncrementGivenNTest(buf, tmpIndex+3, 'u', sizeof("Saturday"), 3);
					break;
				case 'u':
					returnValue = SUN;
					*index += bufferIndexIncrementGivenNTest(buf, tmpIndex+3, 'd', sizeof("Sunday"), 3);
					break;
			}
			break;
		case 'T':
			switch (buf[tmpIndex+1]) {
				case 'h':
					returnValue = THU;
					*index += bufferIndexIncrementGivenNTest(buf, tmpIndex+3, 'r', sizeof("Thursday"), 3);
					break;
				case 'u':
					returnValue = TUE;
					*index += bufferIndexIncrementGivenNTest(buf, tmpIndex+3, 's', sizeof("Tuesday"), 3);
					break;
			}
			break;
		case 'W':
			returnValue = WED;
			*index += bufferIndexIncrementGivenNTest(buf, tmpIndex+3, 'n', sizeof("Wednesday"), 3);
			break;
	}
	return returnValue;
}

/******************************************************************************/
/*
 *		Parse the date and time string.
 */

static time_t dateParse(time_t tip, char_t *cmd)
{
	int index, tmpIndex, weekday, timeValue;
	time_t parsedValue, dateValue;

	parsedValue = (time_t) 0;
	index =	timeValue = 0;
	weekday = parseWeekday(cmd, &index);

	if (weekday >= 0) {
		tmpIndex = index;
		dateValue = parseDate1or2(cmd, &tmpIndex);
		if (dateValue >= 0) {
			index = tmpIndex + 1;
/*
 *			One of these two forms is being used
 *			wkday "," SP date1 SP time SP "GMT"
 *			weekday "," SP date2 SP time SP "GMT"
 */
			timeValue = parseTime(cmd, &index);
			if (timeValue >= 0) {
/*				
 *				Now match up that "GMT" string for completeness
 *				Compute the final value if there were no problems in the parse
 */
				if ((weekday >= 0) &&
					(dateValue >= 0) &&
					(timeValue >= 0)) {
					parsedValue = dateValue + timeValue;
				}
			}
		} else {
/* 
 *			Try the other form - wkday SP date3 SP time SP 4DIGIT
 */
			tmpIndex = index;
			parsedValue = parseDate3Time(cmd, &tmpIndex);
		}
	}

	return parsedValue;
}

#endif /* WEBS_IF_MODIFIED_SUPPORT */

/******************************************************************************/














