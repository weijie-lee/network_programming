/*
 * http_response.c - HTTP response builder implementation
 *
 * Constructs well-formed HTTP/1.1 responses from individual
 * components (status, headers, body) and serializes them into
 * a flat byte buffer suitable for write() / send().
 */

#include "http_response.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* MIME type table                                                     */
/* ------------------------------------------------------------------ */

static const struct {
    const char *ext;
    const char *mime;
} mime_table[] = {
    { ".html",  "text/html"                 },
    { ".htm",   "text/html"                 },
    { ".css",   "text/css"                  },
    { ".js",    "application/javascript"    },
    { ".json",  "application/json"          },
    { ".xml",   "application/xml"           },
    { ".txt",   "text/plain"               },
    { ".csv",   "text/csv"                 },
    { ".png",   "image/png"                },
    { ".jpg",   "image/jpeg"               },
    { ".jpeg",  "image/jpeg"               },
    { ".gif",   "image/gif"                },
    { ".svg",   "image/svg+xml"            },
    { ".ico",   "image/x-icon"             },
    { ".bmp",   "image/bmp"                },
    { ".webp",  "image/webp"               },
    { ".pdf",   "application/pdf"          },
    { ".zip",   "application/zip"          },
    { ".gz",    "application/gzip"         },
    { ".tar",   "application/x-tar"        },
    { ".mp3",   "audio/mpeg"               },
    { ".wav",   "audio/wav"                },
    { ".mp4",   "video/mp4"                },
    { ".webm",  "video/webm"               },
    { ".woff",  "font/woff"                },
    { ".woff2", "font/woff2"               },
    { ".ttf",   "font/ttf"                 },
    { NULL,     NULL                       }
};

/* ------------------------------------------------------------------ */
/* Status code table                                                   */
/* ------------------------------------------------------------------ */

static const struct {
    int         code;
    const char *text;
} status_table[] = {
    { 200, "OK"                    },
    { 201, "Created"               },
    { 204, "No Content"            },
    { 301, "Moved Permanently"     },
    { 302, "Found"                 },
    { 304, "Not Modified"          },
    { 400, "Bad Request"           },
    { 401, "Unauthorized"          },
    { 403, "Forbidden"             },
    { 404, "Not Found"             },
    { 405, "Method Not Allowed"    },
    { 408, "Request Timeout"       },
    { 413, "Payload Too Large"     },
    { 414, "URI Too Long"          },
    { 500, "Internal Server Error" },
    { 501, "Not Implemented"       },
    { 502, "Bad Gateway"           },
    { 503, "Service Unavailable"   },
    { 0,   NULL                    }
};

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */

void http_response_init(struct http_response *resp)
{
    memset(resp, 0, sizeof(*resp));
    resp->status_code = 200;
    strncpy(resp->status_text, "OK", sizeof(resp->status_text) - 1);
    resp->header_count = 0;
    resp->body     = NULL;
    resp->body_len = 0;
}

void http_response_destroy(struct http_response *resp)
{
    if (resp->body) {
        free(resp->body);
        resp->body = NULL;
    }
    resp->body_len = 0;
}

void http_response_set_status(struct http_response *resp,
                              int code, const char *text)
{
    resp->status_code = code;
    if (text) {
        strncpy(resp->status_text, text, sizeof(resp->status_text) - 1);
        resp->status_text[sizeof(resp->status_text) - 1] = '\0';
    } else {
        strncpy(resp->status_text, get_status_text(code),
                sizeof(resp->status_text) - 1);
        resp->status_text[sizeof(resp->status_text) - 1] = '\0';
    }
}

int http_response_add_header(struct http_response *resp,
                             const char *key, const char *value)
{
    if (resp->header_count >= HTTP_RESP_MAX_HEADERS)
        return -1;

    struct http_resp_header *hdr = &resp->headers[resp->header_count];
    strncpy(hdr->key, key, HTTP_RESP_HEADER_KEY - 1);
    hdr->key[HTTP_RESP_HEADER_KEY - 1] = '\0';
    strncpy(hdr->value, value, HTTP_RESP_HEADER_VAL - 1);
    hdr->value[HTTP_RESP_HEADER_VAL - 1] = '\0';

    resp->header_count++;
    return 0;
}

void http_response_set_body(struct http_response *resp,
                            const char *data, int len)
{
    /* Free any previous body */
    if (resp->body) {
        free(resp->body);
        resp->body = NULL;
        resp->body_len = 0;
    }

    if (!data || len <= 0) {
        resp->body = NULL;
        resp->body_len = 0;
        return;
    }

    resp->body = malloc(len + 1);
    if (!resp->body) {
        resp->body_len = 0;
        return;
    }
    memcpy(resp->body, data, len);
    resp->body[len] = '\0';
    resp->body_len = len;
}

int http_response_serialize(const struct http_response *resp,
                            char *buffer, int buffer_size,
                            int head_only)
{
    int offset = 0;
    int n;

    /* Status line */
    n = snprintf(buffer + offset, buffer_size - offset,
                 "HTTP/1.1 %d %s\r\n",
                 resp->status_code, resp->status_text);
    if (n < 0 || offset + n >= buffer_size)
        return -1;
    offset += n;

    /* Headers */
    for (int i = 0; i < resp->header_count; i++) {
        n = snprintf(buffer + offset, buffer_size - offset,
                     "%s: %s\r\n",
                     resp->headers[i].key,
                     resp->headers[i].value);
        if (n < 0 || offset + n >= buffer_size)
            return -1;
        offset += n;
    }

    /* Blank line separating headers from body */
    n = snprintf(buffer + offset, buffer_size - offset, "\r\n");
    if (n < 0 || offset + n >= buffer_size)
        return -1;
    offset += n;

    /* Body (omitted for HEAD responses) */
    if (!head_only && resp->body && resp->body_len > 0) {
        if (offset + resp->body_len > buffer_size)
            return -1;
        memcpy(buffer + offset, resp->body, resp->body_len);
        offset += resp->body_len;
    }

    return offset;
}

const char *get_mime_type(const char *filename)
{
    const char *dot = strrchr(filename, '.');
    if (!dot)
        return "application/octet-stream";

    for (int i = 0; mime_table[i].ext != NULL; i++) {
        if (strcasecmp(dot, mime_table[i].ext) == 0)
            return mime_table[i].mime;
    }
    return "application/octet-stream";
}

const char *get_status_text(int code)
{
    for (int i = 0; status_table[i].text != NULL; i++) {
        if (status_table[i].code == code)
            return status_table[i].text;
    }
    return "Unknown";
}
