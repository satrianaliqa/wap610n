/*
 * form.c -- Form processing (in-memory CGI) for the GoAhead Web server
 *
 * Copyright (c) GoAhead Software Inc., 1995-2000. All Rights Reserved.
 *
 * See the file "license.txt" for usage and redistribution license requirements
 *
 * $Id: form.c,v 1.3 2002/10/24 14:44:50 bporter Exp $
 */

/********************************** Description *******************************/

/*
 *	This module implements the /goform handler. It emulates CGI processing
 *	but performs this in-process and not as an external process. This enables
 *	a very high performance implementation with easy parsing and decoding 
 *	of query strings and posted data.
 */

/*********************************** Includes *********************************/

#include	<unistd.h>
#include	"wsIntrn.h"
#include	"management.h"

/************************************ Locals **********************************/

static sym_fd_t	formSymtab = -1;			/* Symbol table for form handlers */

/************************************* Code ***********************************/
/*
 *	Enforce Same-Origin (Origin/Referer vs Host) on state-changing POST requests
 *	to defend /goform handlers against cross-origin CSRF while permitting
 *	non-browser clients without Origin/Referer and legitimate WebUI forms/XHR.
 */
int websCheckSameOrigin(webs_t wp)
{
	char_t *host;
	char_t *src;
	const char *p;
	const char *end;
	size_t hostLen;
	size_t srcLen;

	if (wp == NULL || (wp->flags & WEBS_POST_REQUEST) == 0) {
		return 1;
	}
	host = websGetVar(wp, T("HTTP_HOST"), T(""));
	if (host == NULL || *host == '\0') {
		return 1;
	}
	src = websGetVar(wp, T("HTTP_ORIGIN"), T(""));
	if (src == NULL || *src == '\0') {
		src = websGetVar(wp, T("HTTP_REFERER"), T(""));
	}
	if (src == NULL || *src == '\0') {
		return 1;
	}
	if (gstrcmp(src, T("null")) == 0) {
		return 0;
	}
	p = (const char *)src;
	if (strncasecmp(p, "http://", 7) == 0) {
		p += 7;
	} else if (strncasecmp(p, "https://", 8) == 0) {
		p += 8;
	} else {
		return 0;
	}
	end = p;
	while (*end != '\0' && *end != '/' && *end != '?' && *end != '#') {
		end++;
	}
	srcLen = (size_t)(end - p);
	hostLen = strlen((const char *)host);
	if (srcLen > 3 && strncmp(p + srcLen - 3, ":80", 3) == 0) {
		srcLen -= 3;
	}
	if (hostLen > 3 && strncmp((const char *)host + hostLen - 3, ":80", 3) == 0) {
		hostLen -= 3;
	}
	if (srcLen == 0 || srcLen != hostLen ||
	    strncasecmp(p, (const char *)host, srcLen) != 0) {
		return 0;
	}
	return 1;
}

static int isReadOnlyFormName(const char_t *formName)
{
	static const char * const readOnlyForms[] = {
		"dumpFirmware",
		"getCurrentWPSStatus",
		"updateBurnProgress",
		"updateLinkStatus",
		"updateWPSStatus",
		"updateSiteSurvey",
		"updateIPAddress",
		"waitDHCPInfo",
		"checkDHCPMode",
		"guiWaitEthernetUP"
	};
	size_t i;

	if (formName == NULL || *formName == '\0') {
		return 0;
	}
	for (i = 0; i < sizeof(readOnlyForms) / sizeof(readOnlyForms[0]); i++) {
		if (gstrcmp(formName, T(readOnlyForms[i])) == 0) {
			return 1;
		}
	}
	return 0;
}

/*
 *	Process a form request. Returns 1 always to indicate it handled the URL
 */

int websFormHandler(webs_t wp, char_t *urlPrefix, char_t *webDir, int arg, 
	char_t *url, char_t *path, char_t *query)
{
	sym_t		*sp;
	char_t		formBuf[FNAMESIZE];
	char_t		*cp, *formName;
	int			(*fn)(void *sock, char_t *path, char_t *args);

	a_assert(websValid(wp));
	a_assert(url && *url);
	a_assert(path && *path == '/');

	websStats.formHits++;

	if (!websCheckSameOrigin(wp)) {
		websError(wp, 403, T("Forbidden: Cross-origin request rejected"));
		return 1;
	}

/*
 *	Extract the form name
 */
	gstrncpy(formBuf, path, TSZ(formBuf) - 1);
	formBuf[TSZ(formBuf) - 1] = '\0';
	if ((formName = gstrchr(&formBuf[1], '/')) == NULL) {
		websError(wp, 200, T("Missing form name"));
		return 1;
	}
	formName++;
	if ((cp = gstrchr(formName, '/')) != NULL) {
		websError(wp, 404, T("Form not found"));
		return 1;
	}

	if ((wp->flags & WEBS_POST_REQUEST) == 0 && !isReadOnlyFormName(formName)) {
		websError(wp, 405, T("Method Not Allowed: POST required"));
		return 1;
	}

/*
 *	Lookup the C form function first and then try tcl (no javascript support 
 *	yet).
 */
	sp = symLookup(formSymtab, formName);
	if (sp == NULL) {
		websError(wp, 404, T("Form is not defined"));
	} else {
		fn = (int (*)(void *, char_t *, char_t *)) sp->content.value.integer;
		a_assert(fn);
		if (fn) {
/*
 *			For good practice, forms must call websDone()
 */
			(*fn)((void*) wp, formName, query);

			/* A precompiled handler (e.g. wireless.o using vfork->fork under
			 * libpthread) can return from an error/redirect path inside the
			 * child process. Terminate the child immediately so it never
			 * returns into GoAhead's main loop as a duplicate HTTP listener. */
			if (websMainPid > 0 && (int)getpid() != websMainPid) {
				childFinishAndExit();
			}

			/* If the form handler returned without calling websDone,
			 * complete the transaction cleanly to prevent CLOSE_WAIT leaks */
			if (websValid(wp)) {
				websDone(wp, 200);
			}
		}
	}
	return 1;
}

/******************************************************************************/
/*
 *	Define a form function in the "form" map space.
 */

int websFormDefine(char_t *name, void (*fn)(webs_t wp, char_t *path, 
	char_t *query))
{
	debug_printf("websFormDefine: Into websFormDefine function.\n");
	debug_printf("websFormDefine: name:%s\n", name);
	a_assert(name && *name);
	a_assert(fn);

	if (fn == NULL) {
		return -1;
	}

	symEnter(formSymtab, name, valueInteger((int) fn), (int) NULL);
	debug_printf("websFormDefine: Exit websFormDefine function.\n");
	return 0;
}

/******************************************************************************/
/*
 *	Open the symbol table for forms.
 */

void websFormOpen()
{
	formSymtab = symOpen(WEBS_SYM_INIT_521);
}

/******************************************************************************/
/*
 *	Close the symbol table for forms.
 */

void websFormClose()
{
	if (formSymtab != -1) {
		symClose(formSymtab);
		formSymtab = -1;
	}
}

/******************************************************************************/
/*
 *	Write a webs header. This is a convenience routine to write a common
 *	header for a form back to the browser.
 */

void websHeader(webs_t wp)
{
	a_assert(websValid(wp));

	websWrite(wp, T("HTTP/1.0 200 OK\n"));

/*
 *	By license terms the following line of code must not be modified
 */
	websWrite(wp, T("Server: %s\r\n"), WEBS_NAME);

	websWrite(wp, T("Pragma: no-cache\n"));
	websWrite(wp, T("Cache-control: no-cache\n"));
	websWrite(wp, T("Content-Type: text/html\n"));
	websWrite(wp, T("\n"));
	websWrite(wp, T("<html>\n"));
}

/******************************************************************************/
/*
 *	Write a webs footer
 */

void websFooter(webs_t wp)
{
	a_assert(websValid(wp));

	websWrite(wp, T("</html>\n"));
}

/******************************************************************************/

