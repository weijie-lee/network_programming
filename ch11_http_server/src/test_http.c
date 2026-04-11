/*
 * test_http.c - Automated test suite for the epoll HTTP server
 *
 * Forks the epoll HTTP server as a child process, then sends various
 * HTTP requests over raw sockets and verifies the responses.
 *
 * Tests:
 *   1. GET existing file          -> 200 OK
 *   2. GET missing file           -> 404 Not Found
 *   3. HEAD request               -> 200 OK, no body
 *   4. Keep-alive (two on one)    -> two 200s on one connection
 *   5. Malformed request          -> 400 Bad Request
 *   6. Unsupported method (DELETE)-> 405 Method Not Allowed
 *   7. Content-Type verification  -> correct MIME for .html
 *   8. Content-Length verification -> matches actual body
 *   9. GET directory (index.html) -> 200 OK
 *  10. GET CSS file               -> correct MIME text/css
 *
 * Build:
 *   gcc -Wall -Wextra -g -I../include -o test_http \
 *       test_http.c http_parser.c http_response.c
 *
 * Run: ./test_http [server_path] [docroot]
 *      Defaults: server=./03_http_server_epoll  docroot=../www
 */

#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define TEST_PORT       19080
#define SERVER_STARTUP_MS 500  /* ms to wait for server to start */
#define RECV_BUF         65536

/* ------------------------------------------------------------------ */
/* Test counters                                                       */
/* ------------------------------------------------------------------ */

static int g_pass = 0;
static int g_fail = 0;

static void check(const char *name, int condition)
{
    if (condition) {
        printf("  [PASS] %s\n", name);
        g_pass++;
    } else {
        printf("  [FAIL] %s\n", name);
        g_fail++;
    }
}

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

static int connect_to_server(void)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(TEST_PORT);
    addr.sin_addr.s_addr = inet_addr("127.0.0.1");

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Send a raw string and receive the full response. */
static int send_recv(int fd, const char *request, char *resp, int resp_size)
{
    /* Send */
    int reqlen = (int)strlen(request);
    int sent = 0;
    while (sent < reqlen) {
        ssize_t n = write(fd, request + sent, reqlen - sent);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return -1;
        }
        sent += (int)n;
    }

    /* Receive until we have a full response (look for \r\n\r\n then body) */
    int total = 0;
    while (total < resp_size - 1) {
        ssize_t n = read(fd, resp + total, resp_size - 1 - total);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        total += (int)n;

        /* Quick check: do we have the complete headers + body? */
        resp[total] = '\0';
        char *hdr_end = strstr(resp, "\r\n\r\n");
        if (hdr_end) {
            /* Try to find Content-Length */
            char *cl = strcasestr(resp, "Content-Length:");
            if (cl) {
                int content_len = atoi(cl + 15);
                int body_start = (int)(hdr_end + 4 - resp);
                int body_have  = total - body_start;
                if (body_have >= content_len)
                    break;
            } else {
                /* No Content-Length, assume what we have is enough */
                break;
            }
        }
    }
    resp[total] = '\0';
    return total;
}

static int get_status_code(const char *resp)
{
    /* "HTTP/1.1 200 OK" */
    const char *p = strstr(resp, "HTTP/");
    if (!p) return -1;
    const char *sp = strchr(p, ' ');
    if (!sp) return -1;
    return atoi(sp + 1);
}

static const char *find_header(const char *resp, const char *key)
{
    /* Case-insensitive search for "Key: value\r\n" */
    static char val_buf[1024];
    int keylen = (int)strlen(key);

    const char *p = resp;
    while ((p = strchr(p, '\n')) != NULL) {
        p++;
        if (strncasecmp(p, key, keylen) == 0 && p[keylen] == ':') {
            const char *v = p + keylen + 1;
            while (*v == ' ') v++;
            const char *eol = strstr(v, "\r\n");
            if (!eol) return NULL;
            int vlen = (int)(eol - v);
            if (vlen >= (int)sizeof(val_buf)) vlen = (int)sizeof(val_buf) - 1;
            memcpy(val_buf, v, vlen);
            val_buf[vlen] = '\0';
            return val_buf;
        }
    }
    return NULL;
}

static const char *find_body(const char *resp)
{
    const char *p = strstr(resp, "\r\n\r\n");
    return p ? p + 4 : NULL;
}

static void msleep(int ms)
{
    struct timespec ts;
    ts.tv_sec  = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

/* ------------------------------------------------------------------ */
/* Test functions                                                      */
/* ------------------------------------------------------------------ */

static void test_get_existing_file(void)
{
    printf("\nTest 1: GET existing file -> 200\n");
    int fd = connect_to_server();
    check("connect", fd >= 0);
    if (fd < 0) return;

    const char *req =
        "GET /index.html HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";

    char resp[RECV_BUF];
    int n = send_recv(fd, req, resp, sizeof(resp));
    check("received response", n > 0);
    check("status 200", get_status_code(resp) == 200);

    const char *body = find_body(resp);
    check("has body", body != NULL && strlen(body) > 0);

    close(fd);
}

static void test_get_missing_file(void)
{
    printf("\nTest 2: GET missing file -> 404\n");
    int fd = connect_to_server();
    check("connect", fd >= 0);
    if (fd < 0) return;

    const char *req =
        "GET /nonexistent_file.html HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";

    char resp[RECV_BUF];
    int n = send_recv(fd, req, resp, sizeof(resp));
    check("received response", n > 0);
    check("status 404", get_status_code(resp) == 404);

    close(fd);
}

static void test_head_request(void)
{
    printf("\nTest 3: HEAD request -> 200, no body\n");
    int fd = connect_to_server();
    check("connect", fd >= 0);
    if (fd < 0) return;

    const char *req =
        "HEAD /index.html HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";

    char resp[RECV_BUF];
    int n = send_recv(fd, req, resp, sizeof(resp));
    check("received response", n > 0);
    check("status 200", get_status_code(resp) == 200);

    /* HEAD must have Content-Length but no body */
    const char *cl = find_header(resp, "Content-Length");
    check("has Content-Length", cl != NULL);

    const char *body = find_body(resp);
    check("no body", body == NULL || strlen(body) == 0);

    close(fd);
}

static void test_keep_alive(void)
{
    printf("\nTest 4: Keep-alive (two requests, one connection)\n");
    int fd = connect_to_server();
    check("connect", fd >= 0);
    if (fd < 0) return;

    /* First request */
    const char *req1 =
        "GET /index.html HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: keep-alive\r\n"
        "\r\n";

    char resp1[RECV_BUF];
    int n1 = send_recv(fd, req1, resp1, sizeof(resp1));
    check("first response received", n1 > 0);
    check("first status 200", get_status_code(resp1) == 200);

    /* Second request on same connection */
    const char *req2 =
        "GET /about.html HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";

    char resp2[RECV_BUF];
    int n2 = send_recv(fd, req2, resp2, sizeof(resp2));
    check("second response received", n2 > 0);
    check("second status 200", get_status_code(resp2) == 200);

    close(fd);
}

static void test_bad_request(void)
{
    printf("\nTest 5: Malformed request -> 400\n");
    int fd = connect_to_server();
    check("connect", fd >= 0);
    if (fd < 0) return;

    /* Send garbage that cannot be parsed as HTTP - no spaces in line */
    const char *req = "GARBAGEWITHOUTSPACES\r\n\r\n";

    char resp[RECV_BUF];
    int n = send_recv(fd, req, resp, sizeof(resp));
    check("received response", n > 0);
    check("status 400", get_status_code(resp) == 400);

    close(fd);
}

static void test_unsupported_method(void)
{
    printf("\nTest 6: Unsupported method (DELETE) -> 405\n");
    int fd = connect_to_server();
    check("connect", fd >= 0);
    if (fd < 0) return;

    const char *req =
        "DELETE /index.html HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";

    char resp[RECV_BUF];
    int n = send_recv(fd, req, resp, sizeof(resp));
    check("received response", n > 0);
    check("status 405", get_status_code(resp) == 405);

    /* Should include Allow header */
    const char *allow = find_header(resp, "Allow");
    check("has Allow header", allow != NULL);

    close(fd);
}

static void test_content_type_html(void)
{
    printf("\nTest 7: Content-Type for .html -> text/html\n");
    int fd = connect_to_server();
    check("connect", fd >= 0);
    if (fd < 0) return;

    const char *req =
        "GET /index.html HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";

    char resp[RECV_BUF];
    int n = send_recv(fd, req, resp, sizeof(resp));
    check("received response", n > 0);

    const char *ct = find_header(resp, "Content-Type");
    check("has Content-Type", ct != NULL);
    check("Content-Type is text/html",
          ct != NULL && strstr(ct, "text/html") != NULL);

    close(fd);
}

static void test_content_length(void)
{
    printf("\nTest 8: Content-Length matches body\n");
    int fd = connect_to_server();
    check("connect", fd >= 0);
    if (fd < 0) return;

    const char *req =
        "GET /data.txt HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";

    char resp[RECV_BUF];
    int n = send_recv(fd, req, resp, sizeof(resp));
    check("received response", n > 0);
    check("status 200", get_status_code(resp) == 200);

    const char *cl_str = find_header(resp, "Content-Length");
    const char *body = find_body(resp);
    if (cl_str && body) {
        int cl = atoi(cl_str);
        int body_len = (int)strlen(body);
        check("Content-Length matches body length", cl == body_len);
    } else {
        check("Content-Length matches body length", 0);
    }

    close(fd);
}

static void test_directory_index(void)
{
    printf("\nTest 9: GET / -> serves index.html (200)\n");
    int fd = connect_to_server();
    check("connect", fd >= 0);
    if (fd < 0) return;

    const char *req =
        "GET / HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";

    char resp[RECV_BUF];
    int n = send_recv(fd, req, resp, sizeof(resp));
    check("received response", n > 0);
    check("status 200", get_status_code(resp) == 200);

    close(fd);
}

static void test_css_mime(void)
{
    printf("\nTest 10: GET .css file -> Content-Type text/css\n");
    int fd = connect_to_server();
    check("connect", fd >= 0);
    if (fd < 0) return;

    const char *req =
        "GET /style.css HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";

    char resp[RECV_BUF];
    int n = send_recv(fd, req, resp, sizeof(resp));
    check("received response", n > 0);
    check("status 200", get_status_code(resp) == 200);

    const char *ct = find_header(resp, "Content-Type");
    check("Content-Type is text/css",
          ct != NULL && strstr(ct, "text/css") != NULL);

    close(fd);
}

/* ------------------------------------------------------------------ */
/* Main: fork server, run tests, kill server                           */
/* ------------------------------------------------------------------ */

int main(int argc, char *argv[])
{
    const char *server_path = (argc > 1) ? argv[1] : "./bin/03_http_server_epoll";
    const char *docroot     = (argc > 2) ? argv[2] : "./www";

    printf("========================================\n");
    printf("  HTTP Server Automated Test Suite\n");
    printf("========================================\n");
    printf("Server : %s\n", server_path);
    printf("Docroot: %s\n", docroot);
    printf("Port   : %d\n", TEST_PORT);

    /* Fork the server */
    pid_t server_pid = fork();
    if (server_pid < 0) {
        perror("fork");
        return 1;
    }

    if (server_pid == 0) {
        /* Child: exec the server */
        char port_str[16];
        snprintf(port_str, sizeof(port_str), "%d", TEST_PORT);

        /* Redirect stdout/stderr to /dev/null to keep test output clean */
        freopen("/dev/null", "w", stdout);
        freopen("/dev/null", "w", stderr);

        execl(server_path, server_path, "-p", port_str, "-d", docroot, NULL);
        perror("execl");
        _exit(1);
    }

    /* Parent: wait for server to start, then run tests */
    printf("Server PID: %d\n", server_pid);
    printf("Waiting for server startup...\n");
    msleep(SERVER_STARTUP_MS);

    /* Verify server is running */
    int test_fd = connect_to_server();
    if (test_fd < 0) {
        fprintf(stderr, "ERROR: Cannot connect to server. Is it running?\n");
        kill(server_pid, SIGKILL);
        waitpid(server_pid, NULL, 0);
        return 1;
    }
    close(test_fd);
    printf("Server is ready.\n");

    /* Run all tests */
    test_get_existing_file();
    test_get_missing_file();
    test_head_request();
    test_keep_alive();
    test_bad_request();
    test_unsupported_method();
    test_content_type_html();
    test_content_length();
    test_directory_index();
    test_css_mime();

    /* Kill the server */
    printf("\nStopping server (PID %d)...\n", server_pid);
    kill(server_pid, SIGINT);
    msleep(200);

    int status;
    if (waitpid(server_pid, &status, WNOHANG) == 0) {
        /* Still running, force kill */
        kill(server_pid, SIGKILL);
        waitpid(server_pid, &status, 0);
    }

    /* Summary */
    printf("\n========================================\n");
    printf("  Results: %d PASSED, %d FAILED\n", g_pass, g_fail);
    printf("========================================\n");

    return (g_fail > 0) ? 1 : 0;
}
