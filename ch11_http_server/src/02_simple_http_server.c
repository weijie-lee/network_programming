/*
 * 02_simple_http_server.c - Single-threaded blocking HTTP server
 *
 * Handles one client at a time.  For each connection it reads HTTP
 * requests, serves static files from a configurable document root
 * (default: ./www/), and supports keep-alive.
 *
 * Supported methods: GET, HEAD
 * Status codes:      200, 404, 405
 *
 * Usage: ./02_simple_http_server [port] [docroot]
 *        Default port:    8080
 *        Default docroot: ./www
 */

#include "http_parser.h"
#include "http_response.h"

#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_PORT     8080
#define DEFAULT_DOCROOT  "./www"
#define READ_BUF_SIZE    8192
#define SEND_BUF_SIZE    (1024 * 1024)   /* 1 MiB max serialized response */
#define FILE_BUF_SIZE    (512 * 1024)    /* 512 KiB max file body */

static volatile int running = 1;

static void sigint_handler(int sig)
{
    (void)sig;
    running = 0;
}

/* ------------------------------------------------------------------ */
/* Logging helper                                                      */
/* ------------------------------------------------------------------ */

static void log_request(const char *method, const char *url,
                        int status, int bytes)
{
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);

    char ts[64];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm);

    printf("[%s] %s %s %d %d\n", ts, method, url, status, bytes);
}

/* ------------------------------------------------------------------ */
/* Path security: reject directory traversal                           */
/* ------------------------------------------------------------------ */

static int path_is_safe(const char *path)
{
    if (strstr(path, ".."))
        return 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Build and send a response for one request                           */
/* ------------------------------------------------------------------ */

static int handle_request(int connfd, struct http_request *req,
                          const char *docroot)
{
    struct http_response resp;
    http_response_init(&resp);

    int head_only = 0;
    int status = 200;
    int bytes_sent = 0;

    /* Only GET and HEAD are supported */
    if (strcmp(req->method, "GET") != 0 &&
        strcmp(req->method, "HEAD") != 0) {
        http_response_set_status(&resp, 405, NULL);
        http_response_add_header(&resp, "Allow", "GET, HEAD");
        http_response_add_header(&resp, "Content-Length", "0");
        status = 405;
        goto send;
    }

    if (strcmp(req->method, "HEAD") == 0)
        head_only = 1;

    /* Extract and decode path */
    char raw_path[1024];
    url_extract_path(req->url, raw_path, sizeof(raw_path));

    char decoded_path[1024];
    url_decode(decoded_path, raw_path);

    if (!path_is_safe(decoded_path)) {
        http_response_set_status(&resp, 403, NULL);
        http_response_add_header(&resp, "Content-Length", "0");
        status = 403;
        goto send;
    }

    /* Build filesystem path */
    char filepath[2048];
    snprintf(filepath, sizeof(filepath), "%s%s", docroot, decoded_path);

    /* If path ends with '/', append index.html */
    size_t fplen = strlen(filepath);
    if (fplen > 0 && filepath[fplen - 1] == '/')
        snprintf(filepath + fplen, sizeof(filepath) - fplen, "index.html");

    /* Check if path is a directory; if so, try index.html */
    struct stat st;
    if (stat(filepath, &st) == 0 && S_ISDIR(st.st_mode)) {
        snprintf(filepath + strlen(filepath),
                 sizeof(filepath) - strlen(filepath),
                 "/index.html");
        if (stat(filepath, &st) != 0) {
            http_response_set_status(&resp, 404, NULL);
            const char *msg = "404 Not Found";
            http_response_set_body(&resp, msg, (int)strlen(msg));
            http_response_add_header(&resp, "Content-Type", "text/plain");
            char cl[32];
            snprintf(cl, sizeof(cl), "%d", resp.body_len);
            http_response_add_header(&resp, "Content-Length", cl);
            status = 404;
            goto send;
        }
    }

    /* Check file exists and is regular */
    if (stat(filepath, &st) != 0 || !S_ISREG(st.st_mode)) {
        http_response_set_status(&resp, 404, NULL);
        const char *msg = "404 Not Found";
        http_response_set_body(&resp, msg, (int)strlen(msg));
        http_response_add_header(&resp, "Content-Type", "text/plain");
        char cl[32];
        snprintf(cl, sizeof(cl), "%d", resp.body_len);
        http_response_add_header(&resp, "Content-Length", cl);
        status = 404;
        goto send;
    }

    /* Read file contents */
    int file_size = (int)st.st_size;
    if (file_size > FILE_BUF_SIZE)
        file_size = FILE_BUF_SIZE;

    char *file_data = malloc(file_size);
    if (!file_data) {
        http_response_set_status(&resp, 500, NULL);
        status = 500;
        goto send;
    }

    int fd = open(filepath, O_RDONLY);
    if (fd < 0) {
        free(file_data);
        http_response_set_status(&resp, 500, NULL);
        status = 500;
        goto send;
    }

    ssize_t nread = read(fd, file_data, file_size);
    close(fd);

    if (nread < 0) {
        free(file_data);
        http_response_set_status(&resp, 500, NULL);
        status = 500;
        goto send;
    }

    /* 200 OK */
    http_response_set_status(&resp, 200, NULL);
    http_response_set_body(&resp, file_data, (int)nread);
    free(file_data);

    /* Content-Type from extension */
    http_response_add_header(&resp, "Content-Type",
                             get_mime_type(filepath));

    /* Content-Length */
    char cl_buf[32];
    snprintf(cl_buf, sizeof(cl_buf), "%d", resp.body_len);
    http_response_add_header(&resp, "Content-Length", cl_buf);

    status = 200;

send:
    /* Connection header */
    http_response_add_header(&resp, "Connection",
                             req->keep_alive ? "keep-alive" : "close");
    http_response_add_header(&resp, "Server", "SimpleHTTP/1.0");

    /* Serialize and send */
    char *send_buf = malloc(SEND_BUF_SIZE);
    if (!send_buf) {
        http_response_destroy(&resp);
        return -1;
    }

    int total = http_response_serialize(&resp, send_buf, SEND_BUF_SIZE,
                                        head_only);
    if (total > 0) {
        ssize_t sent = 0;
        while (sent < total) {
            ssize_t n = write(connfd, send_buf + sent, total - sent);
            if (n <= 0) {
                if (n < 0 && errno == EINTR)
                    continue;
                break;
            }
            sent += n;
        }
        bytes_sent = (int)sent;
    }

    log_request(req->method, req->url, status, bytes_sent);

    free(send_buf);
    http_response_destroy(&resp);

    return req->keep_alive ? 0 : 1;  /* 0 = keep conn, 1 = close */
}

/* ------------------------------------------------------------------ */
/* Handle one connection (possibly multiple keep-alive requests)       */
/* ------------------------------------------------------------------ */

static void handle_connection(int connfd, const char *docroot)
{
    char buf[READ_BUF_SIZE];
    struct http_request req;
    http_request_init(&req);

    /* Accumulated unparsed data */
    char accum[READ_BUF_SIZE * 2];
    int accum_len = 0;

    while (running) {
        ssize_t n = read(connfd, buf, sizeof(buf));
        if (n <= 0)
            break;

        /* Append to accumulation buffer */
        if (accum_len + (int)n > (int)sizeof(accum))
            break;  /* Request too large */
        memcpy(accum + accum_len, buf, n);
        accum_len += (int)n;

        /* Try to parse */
        int consumed = http_request_parse(&req, accum, accum_len);
        if (consumed < 0) {
            /* Bad request - send 400 and close */
            const char *bad =
                "HTTP/1.1 400 Bad Request\r\n"
                "Content-Length: 15\r\n"
                "Connection: close\r\n"
                "\r\n"
                "400 Bad Request";
            write(connfd, bad, strlen(bad));
            break;
        }

        if (req.state == HTTP_STATE_COMPLETE) {
            int should_close = handle_request(connfd, &req, docroot);

            /* Shift remaining data forward */
            if (consumed < accum_len) {
                memmove(accum, accum + consumed, accum_len - consumed);
                accum_len -= consumed;
            } else {
                accum_len = 0;
            }

            if (should_close)
                break;

            /* Reset parser for next request (keep-alive) */
            http_request_reset(&req);
        }
    }

    http_request_reset(&req);
    close(connfd);
}

/* ------------------------------------------------------------------ */
/* Main: create listening socket, accept loop                          */
/* ------------------------------------------------------------------ */

int main(int argc, char *argv[])
{
    int port = DEFAULT_PORT;
    const char *docroot = DEFAULT_DOCROOT;

    if (argc > 1) port = atoi(argv[1]);
    if (argc > 2) docroot = argv[2];

    signal(SIGINT, sigint_handler);
    signal(SIGPIPE, SIG_IGN);

    int listenfd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenfd < 0) {
        perror("socket");
        return 1;
    }

    int opt = 1;
    setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(port);

    if (bind(listenfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(listenfd);
        return 1;
    }

    if (listen(listenfd, 128) < 0) {
        perror("listen");
        close(listenfd);
        return 1;
    }

    printf("[SimpleHTTP] Serving %s on port %d\n", docroot, port);
    printf("[SimpleHTTP] Press Ctrl+C to stop\n");

    while (running) {
        struct sockaddr_in client_addr;
        socklen_t addrlen = sizeof(client_addr);
        int connfd = accept(listenfd, (struct sockaddr *)&client_addr,
                            &addrlen);
        if (connfd < 0) {
            if (errno == EINTR)
                continue;
            perror("accept");
            break;
        }

        handle_connection(connfd, docroot);
    }

    printf("\n[SimpleHTTP] Shutting down.\n");
    close(listenfd);
    return 0;
}
