/*
 * http_parser.c - HTTP request parser implementation
 *
 * Uses a line-buffered state machine to parse HTTP/1.x requests
 * incrementally.  Each call to http_request_parse() feeds new bytes
 * into the machine; the caller checks req->state == HTTP_STATE_COMPLETE
 * to know when a full request has been received.
 */

#include "http_parser.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ------------------------------------------------------------------ */
/* Internal helpers                                                    */
/* ------------------------------------------------------------------ */

/* Convert a single hex character to its numeric value, or -1 on error. */
static int hex_char_to_int(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Strip leading whitespace from a string (returns pointer into s). */
static const char *skip_whitespace(const char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    return s;
}

/* Strip trailing whitespace / CR / LF in-place. */
static void trim_trailing(char *s)
{
    int len = (int)strlen(s);
    while (len > 0 && (s[len - 1] == ' '  || s[len - 1] == '\t' ||
                       s[len - 1] == '\r' || s[len - 1] == '\n'))
        s[--len] = '\0';
}

/* Parse the request line: "METHOD URL VERSION" */
static int parse_request_line(struct http_request *req, const char *line)
{
    /* Method */
    const char *p = line;
    const char *sp = strchr(p, ' ');
    if (!sp) return -1;

    size_t mlen = (size_t)(sp - p);
    if (mlen == 0 || mlen >= HTTP_MAX_METHOD) return -1;
    memcpy(req->method, p, mlen);
    req->method[mlen] = '\0';

    /* URL */
    p = sp + 1;
    sp = strchr(p, ' ');
    if (!sp) return -1;

    size_t ulen = (size_t)(sp - p);
    if (ulen == 0 || ulen >= HTTP_MAX_URL) return -1;
    memcpy(req->url, p, ulen);
    req->url[ulen] = '\0';

    /* Version */
    p = sp + 1;
    size_t vlen = strlen(p);
    if (vlen == 0 || vlen >= HTTP_MAX_VERSION) return -1;
    strncpy(req->version, p, HTTP_MAX_VERSION - 1);
    req->version[HTTP_MAX_VERSION - 1] = '\0';
    trim_trailing(req->version);

    return 0;
}

/* After all headers are parsed, extract semantic information. */
static void finalize_headers(struct http_request *req)
{
    /* Content-Length */
    const char *cl = http_request_get_header(req, "Content-Length");
    if (cl) {
        req->content_length = atoi(cl);
        if (req->content_length < 0)
            req->content_length = 0;
    }

    /* Keep-alive determination */
    const char *conn = http_request_get_header(req, "Connection");
    if (strncasecmp(req->version, "HTTP/1.1", 8) == 0) {
        /* HTTP/1.1 defaults to keep-alive */
        req->keep_alive = 1;
        if (conn && strcasecmp(conn, "close") == 0)
            req->keep_alive = 0;
    } else {
        /* HTTP/1.0 defaults to close */
        req->keep_alive = 0;
        if (conn && strcasecmp(conn, "keep-alive") == 0)
            req->keep_alive = 1;
    }
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */

void http_request_init(struct http_request *req)
{
    memset(req, 0, sizeof(*req));
    req->state          = HTTP_STATE_REQUEST_LINE;
    req->content_length = 0;
    req->keep_alive     = 0;
    req->body           = NULL;
    req->body_len       = 0;
    req->body_received  = 0;
    req->header_count   = 0;
    req->line_len       = 0;
}

void http_request_reset(struct http_request *req)
{
    if (req->body) {
        free(req->body);
        req->body = NULL;
    }
    http_request_init(req);
}

int http_request_parse(struct http_request *req, const char *data, int len)
{
    int consumed = 0;

    while (consumed < len) {
        char c = data[consumed];

        /* ---- Body state: bulk copy, no line buffering ---- */
        if (req->state == HTTP_STATE_BODY) {
            int remaining = req->content_length - req->body_received;
            int available = len - consumed;
            int to_copy   = (available < remaining) ? available : remaining;

            if (!req->body) {
                req->body = malloc(req->content_length + 1);
                if (!req->body)
                    return -1;
            }
            memcpy(req->body + req->body_received, data + consumed, to_copy);
            req->body_received += to_copy;
            consumed += to_copy;

            if (req->body_received >= req->content_length) {
                req->body[req->content_length] = '\0';
                req->body_len = req->content_length;
                req->state = HTTP_STATE_COMPLETE;
            }
            continue;
        }

        /* ---- Already complete ---- */
        if (req->state == HTTP_STATE_COMPLETE)
            break;

        /* ---- Line-buffered states ---- */
        consumed++;

        /* Accumulate characters into line_buf */
        if (req->line_len < HTTP_MAX_LINE - 1) {
            req->line_buf[req->line_len++] = c;
            req->line_buf[req->line_len] = '\0';
        } else {
            return -1;  /* Line too long */
        }

        /* Check for end of line (\r\n) */
        if (req->line_len >= 2 &&
            req->line_buf[req->line_len - 2] == '\r' &&
            req->line_buf[req->line_len - 1] == '\n') {

            /* Remove trailing \r\n */
            req->line_buf[req->line_len - 2] = '\0';
            req->line_len -= 2;

            switch (req->state) {
            case HTTP_STATE_REQUEST_LINE:
                if (req->line_len == 0)
                    break;  /* Skip leading empty lines (RFC 7230 §3.5) */
                if (parse_request_line(req, req->line_buf) < 0)
                    return -1;
                req->state = HTTP_STATE_HEADER_KEY;
                break;

            case HTTP_STATE_HEADER_KEY:
            case HTTP_STATE_HEADER_VALUE:
                if (req->line_len == 0) {
                    /* Empty line => end of headers */
                    finalize_headers(req);
                    if (req->content_length > 0) {
                        req->state = HTTP_STATE_BODY;
                    } else {
                        req->state = HTTP_STATE_COMPLETE;
                    }
                } else {
                    /* Parse "Key: Value" */
                    char *colon = strchr(req->line_buf, ':');
                    if (!colon)
                        return -1;  /* Malformed header */

                    if (req->header_count >= HTTP_MAX_HEADERS)
                        return -1;

                    struct http_header *hdr =
                        &req->headers[req->header_count];

                    /* Key */
                    size_t klen = (size_t)(colon - req->line_buf);
                    if (klen == 0 || klen >= HTTP_MAX_HEADER_KEY)
                        return -1;
                    memcpy(hdr->key, req->line_buf, klen);
                    hdr->key[klen] = '\0';
                    trim_trailing(hdr->key);

                    /* Value */
                    const char *val = skip_whitespace(colon + 1);
                    strncpy(hdr->value, val, HTTP_MAX_HEADER_VAL - 1);
                    hdr->value[HTTP_MAX_HEADER_VAL - 1] = '\0';
                    trim_trailing(hdr->value);

                    req->header_count++;
                    req->state = HTTP_STATE_HEADER_KEY;
                }
                break;

            default:
                break;
            }

            /* Reset line buffer for next line */
            req->line_len = 0;
            req->line_buf[0] = '\0';
        }
    }

    return consumed;
}

const char *http_request_get_header(const struct http_request *req,
                                    const char *key)
{
    for (int i = 0; i < req->header_count; i++) {
        if (strcasecmp(req->headers[i].key, key) == 0)
            return req->headers[i].value;
    }
    return NULL;
}

void url_decode(char *dst, const char *src)
{
    while (*src) {
        if (*src == '%') {
            int hi = hex_char_to_int(src[1]);
            int lo = hex_char_to_int(src[2]);
            if (hi >= 0 && lo >= 0) {
                *dst++ = (char)(hi * 16 + lo);
                src += 3;
            } else {
                *dst++ = *src++;
            }
        } else if (*src == '+') {
            *dst++ = ' ';
            src++;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
}

void url_extract_path(const char *url, char *path_buf, size_t path_buf_size)
{
    const char *q = strchr(url, '?');
    size_t plen;

    if (q)
        plen = (size_t)(q - url);
    else
        plen = strlen(url);

    if (plen >= path_buf_size)
        plen = path_buf_size - 1;

    memcpy(path_buf, url, plen);
    path_buf[plen] = '\0';
}

int url_extract_query(const char *url, char *query_buf, size_t query_buf_size)
{
    const char *q = strchr(url, '?');
    if (!q || *(q + 1) == '\0') {
        query_buf[0] = '\0';
        return 0;
    }
    q++;  /* Skip '?' */
    strncpy(query_buf, q, query_buf_size - 1);
    query_buf[query_buf_size - 1] = '\0';
    return 1;
}

int query_string_parse(const char *query, struct query_param *params,
                       int max_params)
{
    if (!query || *query == '\0')
        return 0;

    /* Work on a copy since we tokenize with strtok */
    char buf[HTTP_MAX_URL];
    strncpy(buf, query, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    int count = 0;
    char *saveptr = NULL;
    char *token = strtok_r(buf, "&", &saveptr);

    while (token && count < max_params) {
        char *eq = strchr(token, '=');
        if (eq) {
            *eq = '\0';
            url_decode(params[count].key, token);
            url_decode(params[count].value, eq + 1);
        } else {
            url_decode(params[count].key, token);
            params[count].value[0] = '\0';
        }
        count++;
        token = strtok_r(NULL, "&", &saveptr);
    }

    return count;
}
