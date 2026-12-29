/*
 * http_serve.c -- Minimal static HTTP/1.0 file server for WAP610N /opt/bin.
 * Usage: http-serve [port] [root_dir]   (defaults: 8080 /tmp)
 * Strict C89 / GNU89 for GCC 3.4.6 ARM uClibc.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>

static const char *mime_for(const char *path)
{
	const char *dot = strrchr(path, '.');
	if (dot == NULL) {
		return "application/octet-stream";
	}
	if (strcmp(dot, ".html") == 0 || strcmp(dot, ".htm") == 0) {
		return "text/html; charset=utf-8";
	}
	if (strcmp(dot, ".css") == 0) {
		return "text/css";
	}
	if (strcmp(dot, ".js") == 0) {
		return "application/javascript";
	}
	if (strcmp(dot, ".json") == 0) {
		return "application/json";
	}
	if (strcmp(dot, ".txt") == 0 || strcmp(dot, ".log") == 0 || strcmp(dot, ".conf") == 0) {
		return "text/plain; charset=utf-8";
	}
	return "application/octet-stream";
}

static void send_err(int fd, int code, const char *msg)
{
	char buf[256];
	int n = snprintf(buf, sizeof(buf),
		"HTTP/1.0 %d %s\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\n%d %s\n",
		code, msg, code, msg);
	if (n > 0) {
		send(fd, buf, (size_t)n, 0);
	}
}

static void handle_client(int fd, const char *root)
{
	char req[1024];
	char method[16];
	char uri[512];
	char full[1024];
	struct stat st;
	ssize_t n;
	char *q;

	n = recv(fd, req, sizeof(req) - 1, 0);
	if (n <= 0) {
		return;
	}
	req[n] = '\0';
	if (sscanf(req, "%15s %511s", method, uri) != 2) {
		send_err(fd, 400, "Bad Request");
		return;
	}
	if (strcmp(method, "GET") != 0 && strcmp(method, "HEAD") != 0) {
		send_err(fd, 405, "Method Not Allowed");
		return;
	}
	q = strchr(uri, '?');
	if (q != NULL) {
		*q = '\0';
	}
	if (uri[0] != '/' || strstr(uri, "..") != NULL) {
		send_err(fd, 403, "Forbidden");
		return;
	}
	snprintf(full, sizeof(full), "%s%s", root, uri);
	if (stat(full, &st) != 0) {
		send_err(fd, 404, "Not Found");
		return;
	}
	if (S_ISDIR(st.st_mode)) {
		DIR *d = opendir(full);
		struct dirent *ent;
		char hdr[256];
		int hn;
		if (d == NULL) {
			send_err(fd, 403, "Forbidden");
			return;
		}
		hn = snprintf(hdr, sizeof(hdr),
			"HTTP/1.0 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n\r\n");
		send(fd, hdr, (size_t)hn, 0);
		if (strcmp(method, "GET") == 0) {
			char line[600];
			hn = snprintf(line, sizeof(line), "<html><body><h3>Index of %s</h3><ul>\n", uri);
			send(fd, line, (size_t)hn, 0);
			while ((ent = readdir(d)) != NULL) {
				if (strcmp(ent->d_name, ".") == 0) {
					continue;
				}
				hn = snprintf(line, sizeof(line), "<li><a href=\"%s%s%s\">%s</a></li>\n",
					uri, (uri[strlen(uri) - 1] == '/') ? "" : "/", ent->d_name, ent->d_name);
				send(fd, line, (size_t)hn, 0);
			}
			send(fd, "</ul></body></html>\n", 20, 0);
		}
		closedir(d);
		return;
	}
	if (!S_ISREG(st.st_mode)) {
		send_err(fd, 403, "Forbidden");
		return;
	}
	{
		FILE *fp = fopen(full, "rb");
		char hdr[256];
		char buf[4096];
		int hn;
		size_t r;
		if (fp == NULL) {
			send_err(fd, 403, "Forbidden");
			return;
		}
		hn = snprintf(hdr, sizeof(hdr),
			"HTTP/1.0 200 OK\r\nContent-Type: %s\r\nContent-Length: %ld\r\nConnection: close\r\n\r\n",
			mime_for(full), (long)st.st_size);
		send(fd, hdr, (size_t)hn, 0);
		if (strcmp(method, "GET") == 0) {
			while ((r = fread(buf, 1, sizeof(buf), fp)) > 0) {
				send(fd, buf, r, 0);
			}
		}
		fclose(fp);
	}
}

int main(int argc, char **argv)
{
	int port = 8080;
	const char *root = "/tmp";
	int sfd;
	int opt = 1;
	struct sockaddr_in sa;

	if (argc >= 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
		printf("Usage: http-serve [port] [root_dir]\n");
		return 0;
	}
	if (argc >= 2) {
		port = atoi(argv[1]);
		if (port < 1 || port > 65535) {
			fprintf(stderr, "http-serve: invalid port\n");
			return 1;
		}
	}
	if (argc >= 3) {
		root = argv[2];
	}
	signal(SIGPIPE, SIG_IGN);
	sfd = socket(AF_INET, SOCK_STREAM, 0);
	if (sfd < 0) {
		perror("socket");
		return 1;
	}
	setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_addr.s_addr = INADDR_ANY;
	sa.sin_port = htons((unsigned short)port);
	if (bind(sfd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
		perror("bind");
		close(sfd);
		return 1;
	}
	if (listen(sfd, 8) < 0) {
		perror("listen");
		close(sfd);
		return 1;
	}
	printf("http-serve: serving %s on 0.0.0.0:%d\n", root, port);
	fflush(stdout);
	for (;;) {
		int cfd = accept(sfd, NULL, NULL);
		if (cfd < 0) {
			continue;
		}
		handle_client(cfd, root);
		close(cfd);
	}
	return 0;
}
