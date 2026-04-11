/*
 * 01_http_parser_demo.c - Demonstrate the HTTP request parser
 *
 * Feeds several sample HTTP request strings through the parser
 * and prints the extracted fields to verify correct operation.
 *
 * Build:
 *   gcc -Wall -Wextra -g -I../include -o 01_http_parser_demo \
 *       01_http_parser_demo.c http_parser.c
 */

#include "http_parser.h"

#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Helper: pretty-print a parsed request                               */
/* ------------------------------------------------------------------ */

static void print_request(const struct http_request *req)
{
    printf("  Method  : %s\n", req->method);
    printf("  URL     : %s\n", req->url);
    printf("  Version : %s\n", req->version);
    printf("  Headers (%d):\n", req->header_count);
    for (int i = 0; i < req->header_count; i++) {
        printf("    %s: %s\n", req->headers[i].key, req->headers[i].value);
    }
    printf("  Keep-Alive   : %s\n", req->keep_alive ? "yes" : "no");
    printf("  Content-Length: %d\n", req->content_length);
    if (req->body && req->body_len > 0)
        printf("  Body    : [%.*s]\n", req->body_len, req->body);

    /* Extract path and query */
    char path[512], query[512];
    url_extract_path(req->url, path, sizeof(path));
    printf("  Path    : %s\n", path);

    if (url_extract_query(req->url, query, sizeof(query))) {
        printf("  Query   : %s\n", query);

        struct query_param params[16];
        int n = query_string_parse(query, params, 16);
        printf("  Params  (%d):\n", n);
        for (int i = 0; i < n; i++)
            printf("    %s = %s\n", params[i].key, params[i].value);
    }
    printf("\n");
}

/* ------------------------------------------------------------------ */
/* Test cases                                                          */
/* ------------------------------------------------------------------ */

static void test_simple_get(void)
{
    printf("=== Test 1: Simple GET request ===\n");

    const char *raw =
        "GET /index.html HTTP/1.1\r\n"
        "Host: localhost:8080\r\n"
        "User-Agent: TestClient/1.0\r\n"
        "Accept: text/html\r\n"
        "Connection: keep-alive\r\n"
        "\r\n";

    struct http_request req;
    http_request_init(&req);

    int consumed = http_request_parse(&req, raw, (int)strlen(raw));
    printf("  Consumed: %d / %d bytes, state: %s\n",
           consumed, (int)strlen(raw),
           req.state == HTTP_STATE_COMPLETE ? "COMPLETE" : "INCOMPLETE");
    print_request(&req);
    http_request_reset(&req);
}

static void test_post_with_body(void)
{
    printf("=== Test 2: POST with body ===\n");

    const char *raw =
        "POST /api/login HTTP/1.1\r\n"
        "Host: www.example.com\r\n"
        "Content-Type: application/x-www-form-urlencoded\r\n"
        "Content-Length: 27\r\n"
        "Connection: close\r\n"
        "\r\n"
        "username=admin&password=123";

    struct http_request req;
    http_request_init(&req);

    int consumed = http_request_parse(&req, raw, (int)strlen(raw));
    printf("  Consumed: %d / %d bytes, state: %s\n",
           consumed, (int)strlen(raw),
           req.state == HTTP_STATE_COMPLETE ? "COMPLETE" : "INCOMPLETE");
    print_request(&req);
    http_request_reset(&req);
}

static void test_url_with_query(void)
{
    printf("=== Test 3: GET with query string and URL encoding ===\n");

    const char *raw =
        "GET /search?q=hello+world&lang=en&page=1 HTTP/1.1\r\n"
        "Host: www.example.com\r\n"
        "Accept: */*\r\n"
        "\r\n";

    struct http_request req;
    http_request_init(&req);

    int consumed = http_request_parse(&req, raw, (int)strlen(raw));
    printf("  Consumed: %d / %d bytes, state: %s\n",
           consumed, (int)strlen(raw),
           req.state == HTTP_STATE_COMPLETE ? "COMPLETE" : "INCOMPLETE");
    print_request(&req);
    http_request_reset(&req);
}

static void test_head_request(void)
{
    printf("=== Test 4: HEAD request ===\n");

    const char *raw =
        "HEAD /about.html HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "\r\n";

    struct http_request req;
    http_request_init(&req);

    int consumed = http_request_parse(&req, raw, (int)strlen(raw));
    printf("  Consumed: %d / %d bytes, state: %s\n",
           consumed, (int)strlen(raw),
           req.state == HTTP_STATE_COMPLETE ? "COMPLETE" : "INCOMPLETE");
    print_request(&req);
    http_request_reset(&req);
}

static void test_incremental_parse(void)
{
    printf("=== Test 5: Incremental (chunked arrival) parsing ===\n");

    const char *full =
        "GET /data.txt HTTP/1.0\r\n"
        "Host: localhost\r\n"
        "Connection: keep-alive\r\n"
        "\r\n";

    int total_len = (int)strlen(full);

    struct http_request req;
    http_request_init(&req);

    /* Feed the request 10 bytes at a time */
    int offset = 0;
    int chunk = 0;
    while (offset < total_len && req.state != HTTP_STATE_COMPLETE) {
        int feed = 10;
        if (offset + feed > total_len)
            feed = total_len - offset;

        int consumed = http_request_parse(&req, full + offset, feed);
        chunk++;
        printf("  Chunk %d: fed %d bytes, consumed %d, state=%d\n",
               chunk, feed, consumed, req.state);

        if (consumed < 0) {
            printf("  ERROR: parse failed\n");
            break;
        }
        offset += consumed;
    }

    printf("  Final state: %s\n",
           req.state == HTTP_STATE_COMPLETE ? "COMPLETE" : "INCOMPLETE");
    print_request(&req);
    http_request_reset(&req);
}

static void test_url_decode(void)
{
    printf("=== Test 6: URL decoding ===\n");

    const char *encoded[] = {
        "hello%20world",
        "a%2Fb%2Fc",
        "name%3Djohn%26age%3D30",
        "caf%C3%A9",
        "100%25+done",
        NULL
    };

    for (int i = 0; encoded[i]; i++) {
        char decoded[256];
        url_decode(decoded, encoded[i]);
        printf("  \"%s\" -> \"%s\"\n", encoded[i], decoded);
    }
    printf("\n");
}

/* ------------------------------------------------------------------ */
/* Main                                                                */
/* ------------------------------------------------------------------ */

int main(void)
{
    printf("HTTP Request Parser Demo\n");
    printf("========================\n\n");

    test_simple_get();
    test_post_with_body();
    test_url_with_query();
    test_head_request();
    test_incremental_parse();
    test_url_decode();

    printf("All demos complete.\n");
    return 0;
}
