/*
 * 06_sendfile_client.c - Simple HTTP GET client
 *
 * Connects to an HTTP server, sends GET request, receives and displays response.
 * Designed to test 05_sendfile_server.c.
 *
 * Usage: ./06_sendfile_client [host] [port] [path]
 *        Default: host=127.0.0.1, port=19400, path=/index.html
 *
 * Alternative testing methods:
 *   curl http://localhost:19400/index.html
 *   curl http://localhost:19400/style.css
 *   curl http://localhost:19400/test.txt
 *   curl http://localhost:19400/           (directory listing)
 *   curl http://localhost:19400/nonexist   (404 test)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>

#define DEFAULT_HOST "127.0.0.1"
#define DEFAULT_PORT 19400
#define DEFAULT_PATH "/index.html"
#define BUF_SIZE     8192

/* Parse HTTP response: separate headers from body */
static int parse_response(char *buf, ssize_t total,
                           char **headers_end, int *status_code)
{
    /* Find end of headers (\r\n\r\n) */
    char *sep = strstr(buf, "\r\n\r\n");
    if (!sep) return -1;

    *headers_end = sep + 4;

    /* Parse status code from first line: "HTTP/1.x NNN ..." */
    if (strncmp(buf, "HTTP/", 5) != 0) return -1;
    char *code_start = strchr(buf, ' ');
    if (!code_start) return -1;
    *status_code = atoi(code_start + 1);

    (void)total;
    return 0;
}

/* Extract Content-Length from headers */
static long get_content_length(const char *headers, size_t hdr_len)
{
    const char *cl = "Content-Length:";
    const char *p = headers;
    const char *end = headers + hdr_len;

    while (p < end) {
        if (strncasecmp(p, cl, strlen(cl)) == 0) {
            return atol(p + strlen(cl));
        }
        /* Move to next line */
        const char *nl = strchr(p, '\n');
        if (!nl) break;
        p = nl + 1;
    }
    return -1;
}

int main(int argc, char *argv[])
{
    const char *host = DEFAULT_HOST;
    int port = DEFAULT_PORT;
    const char *path = DEFAULT_PATH;

    if (argc > 1) host = argv[1];
    if (argc > 2) port = atoi(argv[2]);
    if (argc > 3) path = argv[3];

    printf("=== HTTP GET Client ===\n");
    printf("Connecting to %s:%d%s\n\n", host, port, path);

    /* Resolve host address */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);

    if (inet_pton(AF_INET, host, &addr.sin_addr) <= 0) {
        /* Try DNS resolution */
        struct hostent *he = gethostbyname(host);
        if (!he) {
            fprintf(stderr, "Cannot resolve host: %s\n", host);
            return 1;
        }
        memcpy(&addr.sin_addr, he->h_addr_list[0], (size_t)he->h_length);
    }

    /* Create socket and connect */
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return 1;
    }

    /* Set connect timeout */
    struct timeval tv = {5, 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        return 1;
    }
    printf("Connected.\n");

    /* Build and send HTTP GET request */
    char request[1024];
    int req_len = snprintf(request, sizeof(request),
        "GET %s HTTP/1.1\r\n"
        "Host: %s:%d\r\n"
        "Connection: close\r\n"
        "User-Agent: sendfile-test-client/1.0\r\n"
        "\r\n",
        path, host, port);

    printf("--- Request ---\n%s", request);

    if (send(fd, request, (size_t)req_len, 0) < 0) {
        perror("send");
        close(fd);
        return 1;
    }

    /* Receive response */
    char *response = NULL;
    size_t resp_size = 0;
    size_t resp_cap = 0;
    char buf[BUF_SIZE];
    ssize_t n;

    while ((n = recv(fd, buf, sizeof(buf), 0)) > 0) {
        /* Grow response buffer if needed */
        if (resp_size + (size_t)n >= resp_cap) {
            resp_cap = (resp_cap == 0) ? BUF_SIZE : resp_cap * 2;
            if (resp_cap < resp_size + (size_t)n + 1)
                resp_cap = resp_size + (size_t)n + 1;
            char *tmp = realloc(response, resp_cap);
            if (!tmp) {
                perror("realloc");
                free(response);
                close(fd);
                return 1;
            }
            response = tmp;
        }
        memcpy(response + resp_size, buf, (size_t)n);
        resp_size += (size_t)n;
    }

    close(fd);

    if (!response || resp_size == 0) {
        printf("No response received.\n");
        free(response);
        return 1;
    }

    response[resp_size] = '\0';

    /* Parse response */
    char *body_start = NULL;
    int status_code = 0;
    if (parse_response(response, (ssize_t)resp_size, &body_start, &status_code) < 0) {
        printf("Failed to parse response.\n");
        printf("Raw response (%zu bytes):\n%s\n", resp_size, response);
        free(response);
        return 1;
    }

    /* Print headers */
    size_t hdr_len = (size_t)(body_start - response);
    printf("\n--- Response Headers (status %d) ---\n", status_code);
    fwrite(response, 1, hdr_len, stdout);

    /* Get content length */
    long content_length = get_content_length(response, hdr_len);
    size_t body_len = resp_size - hdr_len;

    printf("--- Response Body (%zu bytes", body_len);
    if (content_length >= 0)
        printf(", Content-Length: %ld", content_length);
    printf(") ---\n");

    /* Print body (limit output for binary files) */
    if (body_len > 0) {
        /* Check if response looks like text */
        int is_text = 1;
        size_t check_len = body_len < 256 ? body_len : 256;
        for (size_t i = 0; i < check_len; i++) {
            unsigned char c = (unsigned char)body_start[i];
            if (c < 32 && c != '\n' && c != '\r' && c != '\t') {
                is_text = 0;
                break;
            }
        }

        if (is_text) {
            fwrite(body_start, 1, body_len, stdout);
            if (body_len > 0 && body_start[body_len - 1] != '\n')
                printf("\n");
        } else {
            printf("[Binary data, %zu bytes]\n", body_len);
        }
    }

    printf("\n--- Summary ---\n");
    printf("Status: %d\n", status_code);
    printf("Headers: %zu bytes\n", hdr_len);
    printf("Body: %zu bytes\n", body_len);
    printf("Total: %zu bytes\n", resp_size);

    free(response);
    return 0;
}
