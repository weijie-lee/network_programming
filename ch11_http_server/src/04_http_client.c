/*
 * 04_http_client.c - Simple HTTP/1.1 client
 *
 * Connects to an HTTP server, sends GET requests, parses the
 * response (status line, headers, body), and prints the results.
 * Supports keep-alive: sends multiple requests over one connection.
 *
 * Usage: ./04_http_client <host> <port> <path> [path2 ...]
 *
 * Example:
 *   ./04_http_client localhost 8080 /index.html /about.html /style.css
 *
 * All paths are requested on the same connection (keep-alive).
 * The last request sends Connection: close.
 */

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define RECV_BUF_SIZE   (1024 * 1024)  /* 1 MiB */
#define SEND_BUF_SIZE   4096

/* ------------------------------------------------------------------ */
/* Minimal response parser                                             */
/* ------------------------------------------------------------------ */

struct http_resp {
    int  status_code;
    char status_text[128];

    /* Selected headers */
    int  content_length;
    int  chunked;
    int  keep_alive;

    /* Raw header block (null-terminated) */
    char *header_block;

    /* Body */
    char *body;
    int   body_len;
};

/*
 * Parse the response that starts at 'data' with length 'len'.
 * Populates 'resp'.  Returns total bytes consumed, or -1 on error.
 */
static int parse_response(struct http_resp *resp, const char *data, int len)
{
    memset(resp, 0, sizeof(*resp));
    resp->content_length = -1;  /* unknown */

    /* Find end of header block (\r\n\r\n) */
    const char *hdr_end = NULL;
    for (int i = 0; i <= len - 4; i++) {
        if (data[i] == '\r' && data[i+1] == '\n' &&
            data[i+2] == '\r' && data[i+3] == '\n') {
            hdr_end = data + i;
            break;
        }
    }
    if (!hdr_end)
        return 0;  /* Need more data */

    int hdr_len = (int)(hdr_end - data);  /* Without the \r\n\r\n */
    int body_start = hdr_len + 4;

    /* Copy header block for later display */
    resp->header_block = malloc(hdr_len + 1);
    if (resp->header_block) {
        memcpy(resp->header_block, data, hdr_len);
        resp->header_block[hdr_len] = '\0';
    }

    /* Parse status line */
    const char *line_end = strstr(data, "\r\n");
    if (!line_end) return -1;

    char status_line[512];
    int slen = (int)(line_end - data);
    if (slen >= (int)sizeof(status_line)) slen = (int)sizeof(status_line) - 1;
    memcpy(status_line, data, slen);
    status_line[slen] = '\0';

    /* "HTTP/1.1 200 OK" */
    char version[32];
    if (sscanf(status_line, "%31s %d", version, &resp->status_code) < 2)
        return -1;

    /* Status text: everything after second space */
    const char *sp1 = strchr(status_line, ' ');
    if (sp1) {
        const char *sp2 = strchr(sp1 + 1, ' ');
        if (sp2) {
            strncpy(resp->status_text, sp2 + 1, sizeof(resp->status_text) - 1);
        }
    }

    /* Scan headers for Content-Length, Transfer-Encoding, Connection */
    const char *p = line_end + 2;  /* Skip first \r\n */
    while (p < hdr_end) {
        const char *next = strstr(p, "\r\n");
        if (!next) break;

        int line_sz = (int)(next - p);
        char line[1024];
        if (line_sz >= (int)sizeof(line)) line_sz = (int)sizeof(line) - 1;
        memcpy(line, p, line_sz);
        line[line_sz] = '\0';

        if (strncasecmp(line, "Content-Length:", 15) == 0) {
            resp->content_length = atoi(line + 15);
        } else if (strncasecmp(line, "Transfer-Encoding:", 18) == 0) {
            if (strstr(line + 18, "chunked"))
                resp->chunked = 1;
        } else if (strncasecmp(line, "Connection:", 11) == 0) {
            const char *val = line + 11;
            while (*val == ' ') val++;
            if (strncasecmp(val, "keep-alive", 10) == 0)
                resp->keep_alive = 1;
            else if (strncasecmp(val, "close", 5) == 0)
                resp->keep_alive = 0;
        }

        p = next + 2;
    }

    /* Determine body length and extract body */
    if (resp->content_length >= 0) {
        int available = len - body_start;
        if (available < resp->content_length)
            return 0;  /* Need more data */

        resp->body_len = resp->content_length;
        resp->body = malloc(resp->body_len + 1);
        if (resp->body) {
            memcpy(resp->body, data + body_start, resp->body_len);
            resp->body[resp->body_len] = '\0';
        }
        return body_start + resp->body_len;
    }

    /* No Content-Length and not chunked: body extends to connection close
       (for simplicity, we only support Content-Length) */
    resp->body = NULL;
    resp->body_len = 0;
    return body_start;
}

static void resp_free(struct http_resp *resp)
{
    if (resp->header_block) {
        free(resp->header_block);
        resp->header_block = NULL;
    }
    if (resp->body) {
        free(resp->body);
        resp->body = NULL;
    }
}

/* ------------------------------------------------------------------ */
/* Connect to server                                                   */
/* ------------------------------------------------------------------ */

static int connect_to(const char *host, int port)
{
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);

    if (inet_pton(AF_INET, host, &addr.sin_addr) <= 0) {
        /* Try DNS resolution */
        struct hostent *he = gethostbyname(host);
        if (!he) {
            fprintf(stderr, "Cannot resolve host: %s\n", host);
            return -1;
        }
        memcpy(&addr.sin_addr, he->h_addr_list[0], he->h_length);
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        return -1;
    }

    return fd;
}

/* ------------------------------------------------------------------ */
/* Send one GET request                                                */
/* ------------------------------------------------------------------ */

static int send_get(int fd, const char *host, int port,
                    const char *path, int keep_alive)
{
    char buf[SEND_BUF_SIZE];
    int n = snprintf(buf, sizeof(buf),
                     "GET %s HTTP/1.1\r\n"
                     "Host: %s:%d\r\n"
                     "User-Agent: MiniHTTPClient/1.0\r\n"
                     "Accept: */*\r\n"
                     "Connection: %s\r\n"
                     "\r\n",
                     path, host, port,
                     keep_alive ? "keep-alive" : "close");

    ssize_t total = 0;
    while (total < n) {
        ssize_t w = write(fd, buf + total, n - total);
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            perror("write");
            return -1;
        }
        total += w;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Receive and parse response                                          */
/* ------------------------------------------------------------------ */

static int recv_response(int fd, struct http_resp *resp)
{
    char *buf = malloc(RECV_BUF_SIZE);
    if (!buf) return -1;

    int total = 0;
    int result;

    while (total < RECV_BUF_SIZE - 1) {
        ssize_t n = read(fd, buf + total, RECV_BUF_SIZE - 1 - total);
        if (n < 0) {
            if (errno == EINTR) continue;
            perror("read");
            free(buf);
            return -1;
        }
        if (n == 0) break;  /* Connection closed */
        total += (int)n;

        /* Try to parse */
        result = parse_response(resp, buf, total);
        if (result < 0) {
            fprintf(stderr, "Failed to parse response\n");
            free(buf);
            return -1;
        }
        if (result > 0) {
            free(buf);
            return 0;
        }
        /* result == 0: need more data, keep reading */
    }

    /* If we get here, try one last parse */
    result = parse_response(resp, buf, total);
    free(buf);
    return (result > 0) ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* Print response                                                      */
/* ------------------------------------------------------------------ */

static void print_response(const struct http_resp *resp, const char *path)
{
    printf("--- Response for GET %s ---\n", path);
    printf("Status: %d %s\n", resp->status_code, resp->status_text);
    printf("Content-Length: %d\n", resp->content_length);
    printf("Keep-Alive: %s\n", resp->keep_alive ? "yes" : "no");

    if (resp->header_block) {
        printf("\nHeaders:\n%s\n", resp->header_block);
    }

    if (resp->body && resp->body_len > 0) {
        int display = resp->body_len;
        if (display > 512) display = 512;
        printf("\nBody (%d bytes, showing first %d):\n%.*s\n",
               resp->body_len, display, display, resp->body);
        if (resp->body_len > 512)
            printf("... (%d more bytes)\n", resp->body_len - 512);
    }
    printf("---\n\n");
}

/* ------------------------------------------------------------------ */
/* Main                                                                */
/* ------------------------------------------------------------------ */

int main(int argc, char *argv[])
{
    if (argc < 4) {
        fprintf(stderr,
                "Usage: %s <host> <port> <path> [path2 ...]\n"
                "Example: %s localhost 8080 /index.html /about.html\n",
                argv[0], argv[0]);
        return 1;
    }

    const char *host = argv[1];
    int port = atoi(argv[2]);
    int npaths = argc - 3;

    printf("Connecting to %s:%d ...\n", host, port);
    int fd = connect_to(host, port);
    if (fd < 0)
        return 1;
    printf("Connected.\n\n");

    for (int i = 0; i < npaths; i++) {
        const char *path = argv[3 + i];
        int is_last = (i == npaths - 1);

        printf(">>> Sending GET %s (keep-alive=%s)\n",
               path, is_last ? "no" : "yes");

        if (send_get(fd, host, port, path, !is_last) < 0)
            break;

        struct http_resp resp;
        if (recv_response(fd, &resp) < 0) {
            fprintf(stderr, "Failed to receive response for %s\n", path);
            break;
        }

        print_response(&resp, path);

        /* If server says close, reconnect for remaining paths */
        if (!resp.keep_alive && !is_last) {
            printf("[Reconnecting — server closed connection]\n\n");
            close(fd);
            fd = connect_to(host, port);
            if (fd < 0) break;
        }

        resp_free(&resp);
    }

    close(fd);
    printf("Done.\n");
    return 0;
}
