/*
 * http_parser.h - HTTP request parser using a finite state machine
 *
 * Incrementally parses HTTP/1.x requests from a byte stream. Designed
 * for use with non-blocking I/O: call http_request_parse() each time
 * new data arrives; the parser remembers its position between calls.
 */

#ifndef HTTP_PARSER_H
#define HTTP_PARSER_H

#include <stddef.h>

/* Maximum sizes */
#define HTTP_MAX_METHOD      16
#define HTTP_MAX_URL         1024
#define HTTP_MAX_VERSION     16
#define HTTP_MAX_HEADER_KEY  128
#define HTTP_MAX_HEADER_VAL  1024
#define HTTP_MAX_HEADERS     64
#define HTTP_MAX_LINE        2048

/* Parser states */
typedef enum {
    HTTP_STATE_REQUEST_LINE,
    HTTP_STATE_HEADER_KEY,
    HTTP_STATE_HEADER_VALUE,
    HTTP_STATE_HEADER_DONE,
    HTTP_STATE_BODY,
    HTTP_STATE_COMPLETE
} http_parse_state;

/* Single header key-value pair */
struct http_header {
    char key[HTTP_MAX_HEADER_KEY];
    char value[HTTP_MAX_HEADER_VAL];
};

/* Parsed HTTP request */
struct http_request {
    /* Request line */
    char method[HTTP_MAX_METHOD];
    char url[HTTP_MAX_URL];
    char version[HTTP_MAX_VERSION];

    /* Headers */
    struct http_header headers[HTTP_MAX_HEADERS];
    int header_count;

    /* Body */
    char *body;
    int   body_len;
    int   content_length;

    /* Connection management */
    int keep_alive;

    /* Internal parser state */
    http_parse_state state;
    char  line_buf[HTTP_MAX_LINE];
    int   line_len;
    int   body_received;
};

/* Query string parameter */
struct query_param {
    char key[256];
    char value[256];
};

/*
 * Initialize a request structure to its default state.
 * Must be called before first use.
 */
void http_request_init(struct http_request *req);

/*
 * Reset a request structure for reuse (e.g. keep-alive).
 * Frees body memory and restores initial state.
 */
void http_request_reset(struct http_request *req);

/*
 * Incrementally parse HTTP request data.
 *
 * Returns:
 *   >0  number of bytes consumed; check req->state == HTTP_STATE_COMPLETE
 *    0  need more data (incomplete request)
 *   -1  parse error (malformed request)
 */
int http_request_parse(struct http_request *req, const char *data, int len);

/*
 * Look up a header value by key (case-insensitive).
 * Returns pointer to value string, or NULL if not found.
 */
const char *http_request_get_header(const struct http_request *req,
                                    const char *key);

/*
 * Decode a URL-encoded string in-place.
 * Handles %XX hex sequences and '+' → space conversion.
 */
void url_decode(char *dst, const char *src);

/*
 * Extract the path component from a URL (everything before '?').
 * Result is written to path_buf (up to path_buf_size bytes).
 */
void url_extract_path(const char *url, char *path_buf, size_t path_buf_size);

/*
 * Extract the query string from a URL (everything after '?').
 * Result is written to query_buf (up to query_buf_size bytes).
 * Returns 0 if no query string, 1 if found.
 */
int url_extract_query(const char *url, char *query_buf, size_t query_buf_size);

/*
 * Parse a query string into key-value pairs.
 * Returns the number of parameters parsed.
 */
int query_string_parse(const char *query, struct query_param *params,
                       int max_params);

#endif /* HTTP_PARSER_H */
