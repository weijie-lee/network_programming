/*
 * http_response.h - HTTP response builder
 *
 * Provides utilities to construct HTTP/1.x response messages:
 * set status, add headers, attach a body, then serialize everything
 * into a byte buffer ready to send over the wire.
 */

#ifndef HTTP_RESPONSE_H
#define HTTP_RESPONSE_H

#include <stddef.h>

#define HTTP_RESP_MAX_HEADERS  32
#define HTTP_RESP_HEADER_KEY   128
#define HTTP_RESP_HEADER_VAL   1024

/* Reuse the same header struct layout as the parser. */
struct http_resp_header {
    char key[HTTP_RESP_HEADER_KEY];
    char value[HTTP_RESP_HEADER_VAL];
};

struct http_response {
    int  status_code;
    char status_text[64];

    struct http_resp_header headers[HTTP_RESP_MAX_HEADERS];
    int header_count;

    char *body;
    int   body_len;
};

/*
 * Initialize a response structure to default values.
 * Sets status to 200 OK with no headers and no body.
 */
void http_response_init(struct http_response *resp);

/*
 * Free any dynamically allocated memory inside the response
 * (currently the body).  Call when the response is no longer needed.
 */
void http_response_destroy(struct http_response *resp);

/*
 * Set the response status code and reason phrase.
 * Example: http_response_set_status(resp, 404, "Not Found");
 */
void http_response_set_status(struct http_response *resp,
                              int code, const char *text);

/*
 * Append a header.  Returns 0 on success, -1 if the header table is full.
 */
int http_response_add_header(struct http_response *resp,
                             const char *key, const char *value);

/*
 * Attach a body (copied into a malloc'd buffer).
 * Automatically sets the Content-Length header.
 * Pass NULL / 0 to clear the body.
 */
void http_response_set_body(struct http_response *resp,
                            const char *data, int len);

/*
 * Serialize the response (status line + headers + blank line + body)
 * into the caller-provided buffer.
 *
 * Returns the total number of bytes written, or -1 if the buffer
 * is too small.  If head_only is non-zero, the body is omitted
 * (useful for HEAD responses).
 */
int http_response_serialize(const struct http_response *resp,
                            char *buffer, int buffer_size,
                            int head_only);

/*
 * Map a file extension to its MIME type.
 * Returns "application/octet-stream" for unknown extensions.
 */
const char *get_mime_type(const char *filename);

/*
 * Map a status code to its standard reason phrase.
 * Returns "Unknown" for unrecognised codes.
 */
const char *get_status_text(int code);

#endif /* HTTP_RESPONSE_H */
