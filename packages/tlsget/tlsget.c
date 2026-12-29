/*
 * tlsget.c -- Minimal native TLS 1.2 HTTP/HTTPS client & SHA-256 helper
 *             for Cisco Linksys WAP610N (STR9100 FA526 / Linux 2.6.16 / uClibc).
 *
 * Uses BearSSL 0.6 static library (pure C89, zero OpenSSL 0.9.8 dependency).
 * Strict C89 / GNU89 for GCC 3.4.6 ARM uClibc.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <netdb.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include <bearssl.h>
#include "ca_anchors.h"

#define TLSGET_MAX_HOPS      6
#define TLSGET_BUF_SIZE      4096
#define TLSGET_HDR_BUF_SIZE  8192
#define TLSGET_URL_SIZE      1024
#define TLSGET_MAX_HEADERS   16

/* 2026-06-01 in BearSSL days since 0000-01-01 (approx 1970-01-01 = 719528) */
#define TLSGET_FALLBACK_DAYS 740132U
#define TLSGET_MIN_EPOCH     1735689600L

typedef struct {
	int is_tls;
	int fd;
	br_ssl_client_context sc;
	br_x509_minimal_context xc;
	unsigned char iobuf[BR_SSL_BUFSIZE_BIDI];
	br_sslio_context ioc;
	int skip_verify;
} tls_conn_t;

typedef struct {
	int code;
	int is_chunked;
	long content_len;
	char location[TLSGET_URL_SIZE];
} http_resp_t;

typedef struct {
	int quiet;
	int insecure;
	int follow;
	int head_only;
	int include_hdr;
	int timeout_sec;
	const char *user_agent;
	const char *out_path;
	const char *custom_hdrs[TLSGET_MAX_HEADERS];
	int num_hdrs;
} tlsget_opts_t;

static int str_eq_ci(const char *a, const char *b)
{
	while (*a != '\0' && *b != '\0') {
		if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
			return 0;
		}
		a++;
		b++;
	}
	return (*a == '\0' && *b == '\0');
}

static int str_starts_ci(const char *s, const char *prefix)
{
	while (*prefix != '\0') {
		if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) {
			return 0;
		}
		s++;
		prefix++;
	}
	return 1;
}

static void print_usage(FILE *fp)
{
	fprintf(fp,
		"Usage: tlsget [options] <url>\n"
		"       tlsget --sha256 <file|->\n"
		"Options:\n"
		"  -o <file|->      Write output to file or stdout (default: stdout)\n"
		"  -L               Follow HTTP redirects (max %d hops)\n"
		"  -m <seconds>     Connect/read timeout in seconds (default: 30)\n"
		"  -k               Skip TLS certificate verification\n"
		"  -I               HEAD request (print response headers only)\n"
		"  -i               Include response headers in output\n"
		"  -q, -s           Quiet / silent mode\n"
		"  -A <agent>       Custom User-Agent header\n"
		"  -H <header>      Extra request header (repeatable)\n"
		"  --sha256 <file>  Compute SHA-256 checksum (use '-' for stdin)\n"
		"  -h, --help       Show this help and exit 0\n",
		TLSGET_MAX_HOPS);
}

static int do_sha256(const char *path)
{
	br_sha256_context ctx;
	unsigned char buf[TLSGET_BUF_SIZE];
	unsigned char digest[32];
	FILE *fp;
	size_t n;
	size_t i;

	if (strcmp(path, "-") == 0) {
		fp = stdin;
	} else {
		fp = fopen(path, "rb");
		if (fp == NULL) {
			fprintf(stderr, "tlsget: cannot open '%s': %s\n", path, strerror(errno));
			return 1;
		}
	}

	br_sha256_init(&ctx);
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
		br_sha256_update(&ctx, buf, n);
	}
	if (ferror(fp)) {
		fprintf(stderr, "tlsget: read error on '%s'\n", path);
		if (fp != stdin) {
			fclose(fp);
		}
		return 1;
	}
	if (fp != stdin) {
		fclose(fp);
	}
	br_sha256_out(&ctx, digest);
	for (i = 0; i < 32; i++) {
		printf("%02x", (unsigned int)digest[i]);
	}
	printf("  %s\n", path);
	return 0;
}

/* Minimal X.509 verifier wrapper for -k (skip certificate verification) */
typedef struct {
	const br_x509_class *vtable;
	br_x509_pkey pkey;
	br_x509_decoder_context dc;
	int err;
} insecure_x509_ctx_t;

static void ix_start_chain(const br_x509_class **ctx, const char *server_name)
{
	insecure_x509_ctx_t *ic = (insecure_x509_ctx_t *)ctx;
	(void)server_name;
	ic->err = 0;
	memset(&ic->pkey, 0, sizeof(ic->pkey));
}

static void ix_start_cert(const br_x509_class **ctx, uint32_t length)
{
	insecure_x509_ctx_t *ic = (insecure_x509_ctx_t *)ctx;
	(void)length;
	br_x509_decoder_init(&ic->dc, 0, 0);
}

static void ix_append(const br_x509_class **ctx, const unsigned char *buf, size_t len)
{
	insecure_x509_ctx_t *ic = (insecure_x509_ctx_t *)ctx;
	if (ic->pkey.key_type == 0) {
		br_x509_decoder_push(&ic->dc, buf, len);
	}
}

static void ix_end_cert(const br_x509_class **ctx)
{
	insecure_x509_ctx_t *ic = (insecure_x509_ctx_t *)ctx;
	br_x509_pkey *pk;
	if (ic->pkey.key_type == 0) {
		pk = br_x509_decoder_get_pkey(&ic->dc);
		if (pk != NULL) {
			ic->pkey = *pk;
		}
	}
}

static unsigned ix_end_chain(const br_x509_class **ctx)
{
	insecure_x509_ctx_t *ic = (insecure_x509_ctx_t *)ctx;
	return (ic->pkey.key_type != 0) ? 0 : BR_ERR_X509_NOT_TRUSTED;
}

static const br_x509_pkey *ix_get_pkey(const br_x509_class *const *ctx, unsigned *usages)
{
	const insecure_x509_ctx_t *ic = (const insecure_x509_ctx_t *)ctx;
	if (usages != NULL) {
		*usages = BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN;
	}
	return (ic->pkey.key_type != 0) ? &ic->pkey : NULL;
}

static const br_x509_class insecure_x509_vtable = {
	sizeof(insecure_x509_ctx_t),
	ix_start_chain,
	ix_start_cert,
	ix_append,
	ix_end_cert,
	ix_end_chain,
	ix_get_pkey
};

static insecure_x509_ctx_t g_ix_ctx;

static int sock_read_cb(void *ctx, unsigned char *buf, size_t len)
{
	int fd = *(int *)ctx;
	for (;;) {
		ssize_t r = recv(fd, buf, len, 0);
		if (r < 0 && errno == EINTR) {
			continue;
		}
		if (r <= 0) {
			return -1;
		}
		return (int)r;
	}
}

static int sock_write_cb(void *ctx, const unsigned char *buf, size_t len)
{
	int fd = *(int *)ctx;
	for (;;) {
		ssize_t w = send(fd, buf, len, 0);
		if (w < 0 && errno == EINTR) {
			continue;
		}
		if (w <= 0) {
			return -1;
		}
		return (int)w;
	}
}

static int conn_read(tls_conn_t *c, void *buf, size_t len)
{
	if (c->is_tls) {
		return br_sslio_read(&c->ioc, buf, len);
	}
	return sock_read_cb(&c->fd, (unsigned char *)buf, len);
}

static int conn_write_all(tls_conn_t *c, const void *buf, size_t len)
{
	if (c->is_tls) {
		if (br_sslio_write_all(&c->ioc, buf, len) != 0) {
			return -1;
		}
		return br_sslio_flush(&c->ioc);
	}
	{
		const unsigned char *p = (const unsigned char *)buf;
		size_t left = len;
		while (left > 0) {
			int w = sock_write_cb(&c->fd, p, left);
			if (w <= 0) {
				return -1;
			}
			p += w;
			left -= (size_t)w;
		}
		return 0;
	}
}

static void conn_close(tls_conn_t *c)
{
	if (c->fd >= 0) {
		if (c->is_tls) {
			br_sslio_close(&c->ioc);
		}
		close(c->fd);
		c->fd = -1;
	}
}

static int seed_entropy(br_ssl_engine_context *eng)
{
	unsigned char seed[32];
	int fd;
	size_t got = 0;
	time_t now;
	pid_t pid;

	fd = open("/dev/urandom", O_RDONLY);
	if (fd >= 0) {
		while (got < sizeof(seed)) {
			ssize_t r = read(fd, seed + got, sizeof(seed) - got);
			if (r <= 0) {
				break;
			}
			got += (size_t)r;
		}
		close(fd);
	}
	if (got < sizeof(seed)) {
		now = time(NULL);
		pid = getpid();
		while (got < sizeof(seed)) {
			seed[got] = (unsigned char)((now >> ((got % 4) * 8)) ^ (pid + got * 31U));
			got++;
		}
	}
	br_ssl_engine_inject_entropy(eng, seed, sizeof(seed));
	return 0;
}

static int tcp_connect_timeout(const char *host, int port, int timeout_sec)
{
	struct hostent *he;
	struct sockaddr_in sa;
	struct in_addr addr;
	int fd;
	int flags;
	int rc;
	struct timeval tv;
	fd_set wfds;
	int so_err = 0;
	socklen_t so_len = sizeof(so_err);

	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons((unsigned short)port);

	if (inet_aton(host, &addr) != 0) {
		sa.sin_addr = addr;
	} else {
		he = gethostbyname(host);
		if (he == NULL || he->h_addr_list[0] == NULL) {
			return -1;
		}
		memcpy(&sa.sin_addr, he->h_addr_list[0], sizeof(sa.sin_addr));
	}

	fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) {
		return -1;
	}
	flags = fcntl(fd, F_GETFL, 0);
	if (flags >= 0) {
		fcntl(fd, F_SETFL, flags | O_NONBLOCK);
	}
	rc = connect(fd, (struct sockaddr *)&sa, sizeof(sa));
	if (rc < 0 && errno != EINPROGRESS) {
		close(fd);
		return -1;
	}
	if (rc != 0) {
		FD_ZERO(&wfds);
		FD_SET(fd, &wfds);
		tv.tv_sec = timeout_sec;
		tv.tv_usec = 0;
		rc = select(fd + 1, NULL, &wfds, NULL, &tv);
		if (rc <= 0) {
			close(fd);
			return -1;
		}
		if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &so_len) < 0 || so_err != 0) {
			close(fd);
			return -1;
		}
	}
	if (flags >= 0) {
		fcntl(fd, F_SETFL, flags);
	}
	tv.tv_sec = timeout_sec;
	tv.tv_usec = 0;
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
	return fd;
}

static int parse_url(const char *url, int *is_tls, char *host, size_t host_sz,
	int *port, char *path, size_t path_sz, char *auth, size_t auth_sz)
{
	const char *p;
	const char *slash;
	const char *qmark;
	const char *hp_end;
	const char *at;
	const char *colon;
	size_t hp_len;
	char hp[256];

	*is_tls = 0;
	*port = 80;
	if (auth_sz > 0) {
		auth[0] = '\0';
	}
	if (strncmp(url, "https://", 8) == 0) {
		*is_tls = 1;
		*port = 443;
		p = url + 8;
	} else if (strncmp(url, "http://", 7) == 0) {
		*is_tls = 0;
		*port = 80;
		p = url + 7;
	} else {
		return -1;
	}

	slash = strchr(p, '/');
	qmark = strchr(p, '?');
	if (slash != NULL && (qmark == NULL || slash < qmark)) {
		hp_end = slash;
		snprintf(path, path_sz, "%s", slash);
	} else if (qmark != NULL) {
		hp_end = qmark;
		snprintf(path, path_sz, "/%s", qmark);
	} else {
		hp_end = p + strlen(p);
		snprintf(path, path_sz, "/");
	}
	hp_len = (size_t)(hp_end - p);
	if (hp_len == 0 || hp_len >= sizeof(hp)) {
		return -1;
	}
	memcpy(hp, p, hp_len);
	hp[hp_len] = '\0';

	at = strrchr(hp, '@');
	if (at != NULL) {
		size_t alen = (size_t)(at - hp);
		if (alen >= auth_sz) {
			return -1;
		}
		memcpy(auth, hp, alen);
		auth[alen] = '\0';
		p = at + 1;
	} else {
		p = hp;
	}

	colon = strrchr(p, ':');
	if (colon != NULL) {
		size_t hlen = (size_t)(colon - p);
		char *endp = NULL;
		long pv = strtol(colon + 1, &endp, 10);
		if (hlen == 0 || hlen >= host_sz || endp == colon + 1 || *endp != '\0' || pv < 1 || pv > 65535) {
			return -1;
		}
		memcpy(host, p, hlen);
		host[hlen] = '\0';
		*port = (int)pv;
	} else {
		if (strlen(p) == 0 || strlen(p) >= host_sz) {
			return -1;
		}
		snprintf(host, host_sz, "%s", p);
	}
	return 0;
}

static void b64_encode(const char *src, char *dst, size_t dst_sz)
{
	static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	size_t len = strlen(src);
	size_t i = 0;
	size_t o = 0;

	while (i < len && o + 5 < dst_sz) {
		unsigned int a = (unsigned char)src[i++];
		unsigned int b = (i < len) ? (unsigned char)src[i++] : 0;
		unsigned int c = (i < len) ? (unsigned char)src[i++] : 0;
		unsigned int n = (a << 16) | (b << 8) | c;
		int pad = (int)(i - len);
		dst[o++] = tbl[(n >> 18) & 63];
		dst[o++] = tbl[(n >> 12) & 63];
		dst[o++] = (pad >= 2) ? '=' : tbl[(n >> 6) & 63];
		dst[o++] = (pad >= 1) ? '=' : tbl[n & 63];
	}
	/* Fix exact padding for trailing 1 or 2 bytes */
	if (len % 3 == 1 && o >= 2) {
		dst[o - 2] = '=';
		dst[o - 1] = '=';
	} else if (len % 3 == 2 && o >= 1) {
		dst[o - 1] = '=';
	}
	dst[o] = '\0';
}

static int parse_response_headers(const char *hdr, size_t hdr_len, http_resp_t *resp)
{
	const char *p = hdr;
	const char *end = hdr + hdr_len;
	int first = 1;

	memset(resp, 0, sizeof(*resp));
	resp->content_len = -1;

	while (p < end) {
		const char *nl = memchr(p, '\n', (size_t)(end - p));
		size_t llen = (nl != NULL) ? (size_t)(nl - p) : (size_t)(end - p);
		char line[1024];

		if (llen >= sizeof(line)) {
			llen = sizeof(line) - 1;
		}
		memcpy(line, p, llen);
		line[llen] = '\0';
		while (llen > 0 && (line[llen - 1] == '\r' || line[llen - 1] == ' ' || line[llen - 1] == '\t')) {
			line[--llen] = '\0';
		}
		if (first) {
			char *sp = strchr(line, ' ');
			if (sp == NULL) {
				return -1;
			}
			resp->code = atoi(sp + 1);
			first = 0;
		} else if (llen == 0) {
			break;
		} else if (str_starts_ci(line, "Content-Length:")) {
			const char *v = line + 15;
			while (*v == ' ' || *v == '\t') {
				v++;
			}
			resp->content_len = strtol(v, NULL, 10);
		} else if (str_starts_ci(line, "Transfer-Encoding:")) {
			const char *v = line + 18;
			while (*v == ' ' || *v == '\t') {
				v++;
			}
			if (str_starts_ci(v, "chunked") || strstr(v, "chunked") != NULL) {
				resp->is_chunked = 1;
			}
		} else if (str_starts_ci(line, "Location:")) {
			const char *v = line + 9;
			while (*v == ' ' || *v == '\t') {
				v++;
			}
			snprintf(resp->location, sizeof(resp->location), "%s", v);
		}
		if (nl == NULL) {
			break;
		}
		p = nl + 1;
	}
	return 0;
}

typedef struct {
	tls_conn_t *c;
	unsigned char buf[TLSGET_BUF_SIZE];
	size_t pos;
	size_t len;
} buf_reader_t;

static int br_read_byte(buf_reader_t *r)
{
	if (r->pos >= r->len) {
		int n = conn_read(r->c, r->buf, sizeof(r->buf));
		if (n <= 0) {
			return -1;
		}
		r->pos = 0;
		r->len = (size_t)n;
	}
	return (int)r->buf[r->pos++];
}

static int read_chunked_body(buf_reader_t *r, FILE *outfp)
{
	for (;;) {
		char szline[64];
		size_t si = 0;
		int ch;
		long csize;
		char *endp = NULL;
		long left;

		for (;;) {
			ch = br_read_byte(r);
			if (ch < 0) {
				return -1;
			}
			if (ch == '\n') {
				break;
			}
			if (ch != '\r' && si + 1 < sizeof(szline)) {
				szline[si++] = (char)ch;
			}
		}
		szline[si] = '\0';
		csize = strtol(szline, &endp, 16);
		if (endp == szline || csize < 0) {
			return -1;
		}
		if (csize == 0) {
			break;
		}
		left = csize;
		while (left > 0) {
			size_t avail = r->len - r->pos;
			size_t take;
			if (avail == 0) {
				int n = conn_read(r->c, r->buf, sizeof(r->buf));
				if (n <= 0) {
					return -1;
				}
				r->pos = 0;
				r->len = (size_t)n;
				avail = r->len;
			}
			take = ((long)avail < left) ? avail : (size_t)left;
			if (fwrite(r->buf + r->pos, 1, take, outfp) != take) {
				return -1;
			}
			r->pos += take;
			left -= (long)take;
		}
		/* Consume trailing CRLF after chunk payload */
		ch = br_read_byte(r);
		if (ch == '\r') {
			br_read_byte(r);
		}
	}
	return 0;
}

static int resolve_redirect(const char *base_url, const char *base_host, int base_port,
	int base_tls, const char *base_path, const char *loc, char *out_url, size_t out_sz)
{
	(void)base_url;
	if (strncmp(loc, "http://", 7) == 0 || strncmp(loc, "https://", 8) == 0) {
		snprintf(out_url, out_sz, "%s", loc);
		return 0;
	}
	if (strncmp(loc, "//", 2) == 0) {
		snprintf(out_url, out_sz, "%s:%s", base_tls ? "https" : "http", loc);
		return 0;
	}
	if (loc[0] == '/') {
		if ((base_tls && base_port == 443) || (!base_tls && base_port == 80)) {
			snprintf(out_url, out_sz, "%s://%s%s", base_tls ? "https" : "http", base_host, loc);
		} else {
			snprintf(out_url, out_sz, "%s://%s:%d%s", base_tls ? "https" : "http", base_host, base_port, loc);
		}
		return 0;
	}
	{
		char dir[TLSGET_URL_SIZE];
		char *ls;
		snprintf(dir, sizeof(dir), "%s", base_path);
		ls = strrchr(dir, '/');
		if (ls != NULL) {
			ls[1] = '\0';
		} else {
			strcpy(dir, "/");
		}
		if ((base_tls && base_port == 443) || (!base_tls && base_port == 80)) {
			snprintf(out_url, out_sz, "%s://%s%s%s", base_tls ? "https" : "http", base_host, dir, loc);
		} else {
			snprintf(out_url, out_sz, "%s://%s:%d%s%s", base_tls ? "https" : "http", base_host, base_port, dir, loc);
		}
	}
	return 0;
}

static int fetch_url(const tlsget_opts_t *opts, const char *initial_url)
{
	char cur_url[TLSGET_URL_SIZE];
	char prev_host[256];
	int prev_port = 0;
	int hop = 0;
	int strip_auth = 0;
	FILE *outfp = NULL;
	int close_out = 0;
	int rc = 1;

	snprintf(cur_url, sizeof(cur_url), "%s", initial_url);
	prev_host[0] = '\0';

	while (hop <= TLSGET_MAX_HOPS) {
		int is_tls = 0;
		int port = 80;
		char host[256];
		char path[TLSGET_URL_SIZE];
		char auth[256];
		char req[2048];
		char hdrbuf[TLSGET_HDR_BUF_SIZE];
		size_t hdr_len = 0;
		size_t hdr_end = 0;
		int rlen;
		tls_conn_t conn;
		buf_reader_t br;
		http_resp_t resp;
		int i;
		int req_len;
		int is_redir;

		if (parse_url(cur_url, &is_tls, host, sizeof(host), &port, path, sizeof(path), auth, sizeof(auth)) != 0) {
			if (!opts->quiet) {
				fprintf(stderr, "tlsget: invalid URL '%s'\n", cur_url);
			}
			return 3;
		}
		if (hop > 0 && (!str_eq_ci(host, prev_host) || port != prev_port)) {
			strip_auth = 1;
		}

		memset(&conn, 0, sizeof(conn));
		conn.fd = tcp_connect_timeout(host, port, opts->timeout_sec);
		conn.is_tls = is_tls;
		if (conn.fd < 0) {
			if (!opts->quiet) {
				fprintf(stderr, "tlsget: failed to connect to %s:%d\n", host, port);
			}
			return 7;
		}

		if (is_tls) {
			if (opts->insecure) {
				memset(&g_ix_ctx, 0, sizeof(g_ix_ctx));
				g_ix_ctx.vtable = &insecure_x509_vtable;
				br_ssl_client_init_full(&conn.sc, &conn.xc, TAs, TAs_NUM);
				br_ssl_engine_set_x509(&conn.sc.eng, &g_ix_ctx.vtable);
			} else {
				time_t now = time(NULL);
				br_ssl_client_init_full(&conn.sc, &conn.xc, TAs, TAs_NUM);
				if (now < TLSGET_MIN_EPOCH) {
					br_x509_minimal_set_time(&conn.xc, TLSGET_FALLBACK_DAYS, 0);
				}
			}
			seed_entropy(&conn.sc.eng);
			br_ssl_engine_set_buffer(&conn.sc.eng, conn.iobuf, sizeof(conn.iobuf), 1);
			br_ssl_client_reset(&conn.sc, host, 0);
			br_sslio_init(&conn.ioc, &conn.sc.eng, sock_read_cb, &conn.fd, sock_write_cb, &conn.fd);
		}

		if ((is_tls && port == 443) || (!is_tls && port == 80)) {
			req_len = snprintf(req, sizeof(req),
				"%s %s HTTP/1.1\r\n"
				"Host: %s\r\n"
				"User-Agent: %s\r\n"
				"Accept: */*\r\n"
				"Connection: close\r\n",
				opts->head_only ? "HEAD" : "GET",
				path, host, opts->user_agent);
		} else {
			req_len = snprintf(req, sizeof(req),
				"%s %s HTTP/1.1\r\n"
				"Host: %s:%d\r\n"
				"User-Agent: %s\r\n"
				"Accept: */*\r\n"
				"Connection: close\r\n",
				opts->head_only ? "HEAD" : "GET",
				path, host, port, opts->user_agent);
		}
		if (auth[0] != '\0' && req_len > 0 && (size_t)req_len < sizeof(req)) {
			char b64[384];
			b64_encode(auth, b64, sizeof(b64));
			req_len += snprintf(req + req_len, sizeof(req) - (size_t)req_len,
				"Authorization: Basic %s\r\n", b64);
		}
		for (i = 0; i < opts->num_hdrs && req_len > 0 && (size_t)req_len < sizeof(req); i++) {
			if (strip_auth && str_starts_ci(opts->custom_hdrs[i], "Authorization:")) {
				continue;
			}
			req_len += snprintf(req + req_len, sizeof(req) - (size_t)req_len,
				"%s\r\n", opts->custom_hdrs[i]);
		}
		if (req_len > 0 && (size_t)req_len + 2 < sizeof(req)) {
			req[req_len++] = '\r';
			req[req_len++] = '\n';
			req[req_len] = '\0';
		}

		if (conn_write_all(&conn, req, (size_t)req_len) != 0) {
			if (!opts->quiet) {
				int err = is_tls ? br_ssl_engine_last_error(&conn.sc.eng) : errno;
				fprintf(stderr, "tlsget: TLS/HTTP write failed (err=%d)\n", err);
			}
			conn_close(&conn);
			return 35;
		}

		/* Read headers until \r\n\r\n or \n\n */
		memset(&br, 0, sizeof(br));
		br.c = &conn;
		while (hdr_len + 1 < sizeof(hdrbuf)) {
			int ch = br_read_byte(&br);
			if (ch < 0) {
				break;
			}
			hdrbuf[hdr_len++] = (char)ch;
			if (hdr_len >= 4 &&
			    hdrbuf[hdr_len - 4] == '\r' && hdrbuf[hdr_len - 3] == '\n' &&
			    hdrbuf[hdr_len - 2] == '\r' && hdrbuf[hdr_len - 1] == '\n') {
				hdr_end = hdr_len;
				break;
			}
			if (hdr_len >= 2 &&
			    hdrbuf[hdr_len - 2] == '\n' && hdrbuf[hdr_len - 1] == '\n') {
				hdr_end = hdr_len;
				break;
			}
		}
		hdrbuf[hdr_len] = '\0';
		if (hdr_end == 0) {
			if (!opts->quiet) {
				int err = is_tls ? br_ssl_engine_last_error(&conn.sc.eng) : errno;
				fprintf(stderr, "tlsget: empty or invalid HTTP response (err=%d)\n", err);
			}
			conn_close(&conn);
			return 52;
		}
		if (parse_response_headers(hdrbuf, hdr_end, &resp) != 0) {
			if (!opts->quiet) {
				fprintf(stderr, "tlsget: malformed HTTP status line\n");
			}
			conn_close(&conn);
			return 52;
		}

		is_redir = (resp.code == 301 || resp.code == 302 ||
		            resp.code == 303 || resp.code == 307 || resp.code == 308);
		if (opts->follow && is_redir && resp.location[0] != '\0') {
			char next_url[TLSGET_URL_SIZE];
			conn_close(&conn);
			if (hop >= TLSGET_MAX_HOPS) {
				if (!opts->quiet) {
					fprintf(stderr, "tlsget: too many redirects (%d)\n", TLSGET_MAX_HOPS);
				}
				return 47;
			}
			snprintf(prev_host, sizeof(prev_host), "%s", host);
			prev_port = port;
			resolve_redirect(cur_url, host, port, is_tls, path, resp.location, next_url, sizeof(next_url));
			snprintf(cur_url, sizeof(cur_url), "%s", next_url);
			hop++;
			continue;
		}

		if (opts->out_path != NULL && strcmp(opts->out_path, "-") != 0) {
			outfp = fopen(opts->out_path, "wb");
			if (outfp == NULL) {
				if (!opts->quiet) {
					fprintf(stderr, "tlsget: cannot open output '%s': %s\n", opts->out_path, strerror(errno));
				}
				conn_close(&conn);
				return 23;
			}
			close_out = 1;
		} else {
			outfp = stdout;
		}

		if (opts->head_only || opts->include_hdr) {
			fwrite(hdrbuf, 1, hdr_end, outfp);
		}
		if (!opts->head_only) {
			if (resp.is_chunked) {
				if (read_chunked_body(&br, outfp) != 0) {
					if (!opts->quiet) {
						fprintf(stderr, "tlsget: chunked transfer read error\n");
					}
					rc = 18;
					goto cleanup;
				}
			} else {
				long got = 0;
				size_t avail = br.len - br.pos;
				if (avail > 0) {
					size_t take = avail;
					if (resp.content_len >= 0 && (long)take > resp.content_len) {
						take = (size_t)resp.content_len;
					}
					if (fwrite(br.buf + br.pos, 1, take, outfp) != take) {
						rc = 23;
						goto cleanup;
					}
					got += (long)take;
				}
				while (resp.content_len < 0 || got < resp.content_len) {
					unsigned char tmp[TLSGET_BUF_SIZE];
					rlen = conn_read(&conn, tmp, sizeof(tmp));
					if (rlen <= 0) {
						break;
					}
					if (resp.content_len >= 0 && got + rlen > resp.content_len) {
						rlen = (int)(resp.content_len - got);
					}
					if (fwrite(tmp, 1, (size_t)rlen, outfp) != (size_t)rlen) {
						rc = 23;
						goto cleanup;
					}
					got += rlen;
				}
				if (resp.content_len >= 0 && got < resp.content_len) {
					if (!opts->quiet) {
						fprintf(stderr, "tlsget: truncated body (%ld/%ld bytes)\n", got, resp.content_len);
					}
					rc = 18;
					goto cleanup;
				}
			}
		}

		fflush(outfp);
		if (resp.code >= 400) {
			if (!opts->quiet) {
				fprintf(stderr, "tlsget: server returned HTTP %d\n", resp.code);
			}
			rc = 22;
		} else {
			rc = 0;
		}

cleanup:
		conn_close(&conn);
		if (close_out && outfp != NULL) {
			fclose(outfp);
			if (rc != 0 && opts->out_path != NULL) {
				unlink(opts->out_path);
			}
		}
		return rc;
	}
	return 47;
}

int main(int argc, char **argv)
{
	tlsget_opts_t opts;
	const char *url = NULL;
	int i;

	signal(SIGPIPE, SIG_IGN);
	memset(&opts, 0, sizeof(opts));
	opts.timeout_sec = 30;
	opts.user_agent = "tlsget/1.0 (wap610n; BearSSL-0.6)";

	if (argc >= 2 && strcmp(argv[1], "--sha256") == 0) {
		if (argc < 3) {
			fprintf(stderr, "tlsget: --sha256 requires a file path or '-'\n");
			return 2;
		}
		return do_sha256(argv[2]);
	}

	for (i = 1; i < argc; i++) {
		const char *arg = argv[i];
		if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
			print_usage(stdout);
			return 0;
		} else if (strcmp(arg, "-L") == 0) {
			opts.follow = 1;
		} else if (strcmp(arg, "-k") == 0) {
			opts.insecure = 1;
		} else if (strcmp(arg, "-I") == 0) {
			opts.head_only = 1;
		} else if (strcmp(arg, "-i") == 0) {
			opts.include_hdr = 1;
		} else if (strcmp(arg, "-q") == 0 || strcmp(arg, "-s") == 0) {
			opts.quiet = 1;
		} else if (strcmp(arg, "-o") == 0 && i + 1 < argc) {
			opts.out_path = argv[++i];
		} else if (strcmp(arg, "-m") == 0 && i + 1 < argc) {
			opts.timeout_sec = atoi(argv[++i]);
			if (opts.timeout_sec < 1 || opts.timeout_sec > 300) {
				opts.timeout_sec = 30;
			}
		} else if (strcmp(arg, "-A") == 0 && i + 1 < argc) {
			opts.user_agent = argv[++i];
		} else if (strcmp(arg, "-H") == 0 && i + 1 < argc) {
			if (opts.num_hdrs < TLSGET_MAX_HEADERS) {
				opts.custom_hdrs[opts.num_hdrs++] = argv[++i];
			} else {
				i++;
			}
		} else if (arg[0] == '-' && arg[1] != '\0') {
			fprintf(stderr, "tlsget: unknown option '%s'\n", arg);
			return 2;
		} else {
			url = arg;
		}
	}

	if (url == NULL) {
		print_usage(stderr);
		return 2;
	}
	return fetch_url(&opts, url);
}
