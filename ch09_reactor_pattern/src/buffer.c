/**
 * buffer.c - Dynamic read/write buffer implementation
 */

#include "buffer.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/uio.h>  /* readv */
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Lifecycle                                                          */
/* ------------------------------------------------------------------ */

int buffer_init(struct buffer *buf, size_t initial_capacity)
{
    if (initial_capacity == 0)
        initial_capacity = BUFFER_INITIAL_CAPACITY;

    buf->data = malloc(initial_capacity);
    if (!buf->data)
        return -1;

    buf->read_index  = 0;
    buf->write_index = 0;
    buf->capacity    = initial_capacity;
    return 0;
}

void buffer_destroy(struct buffer *buf)
{
    free(buf->data);
    buf->data        = NULL;
    buf->read_index  = 0;
    buf->write_index = 0;
    buf->capacity    = 0;
}

/* ------------------------------------------------------------------ */
/* Queries                                                            */
/* ------------------------------------------------------------------ */

size_t buffer_readable_bytes(const struct buffer *buf)
{
    return buf->write_index - buf->read_index;
}

size_t buffer_writable_bytes(const struct buffer *buf)
{
    return buf->capacity - buf->write_index;
}

char *buffer_read_ptr(const struct buffer *buf)
{
    return buf->data + buf->read_index;
}

char *buffer_write_ptr(const struct buffer *buf)
{
    return buf->data + buf->write_index;
}

/* ------------------------------------------------------------------ */
/* Internal helpers                                                   */
/* ------------------------------------------------------------------ */

/* Ensure at least `len` bytes are writable, compacting or growing as needed. */
static int buffer_ensure_writable(struct buffer *buf, size_t len)
{
    if (buffer_writable_bytes(buf) >= len)
        return 0;

    /* Try compacting first: reclaim consumed space at the front. */
    size_t readable = buffer_readable_bytes(buf);
    if (buf->read_index + buffer_writable_bytes(buf) >= len) {
        memmove(buf->data, buf->data + buf->read_index, readable);
        buf->read_index  = 0;
        buf->write_index = readable;
        return 0;
    }

    /* Must grow. */
    size_t new_cap = buf->capacity * 2;
    size_t needed  = buf->write_index + len;
    if (new_cap < needed)
        new_cap = needed;

    char *new_data = realloc(buf->data, new_cap);
    if (!new_data)
        return -1;

    buf->data     = new_data;
    buf->capacity = new_cap;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Mutations                                                          */
/* ------------------------------------------------------------------ */

int buffer_append(struct buffer *buf, const char *data, size_t len)
{
    if (buffer_ensure_writable(buf, len) < 0)
        return -1;

    memcpy(buf->data + buf->write_index, data, len);
    buf->write_index += len;
    return 0;
}

void buffer_retrieve(struct buffer *buf, size_t len)
{
    if (len >= buffer_readable_bytes(buf)) {
        buffer_retrieve_all(buf);
    } else {
        buf->read_index += len;
    }
}

void buffer_retrieve_all(struct buffer *buf)
{
    buf->read_index  = 0;
    buf->write_index = 0;
}

void buffer_compact(struct buffer *buf)
{
    size_t readable = buffer_readable_bytes(buf);
    if (buf->read_index == 0)
        return;

    memmove(buf->data, buf->data + buf->read_index, readable);
    buf->read_index  = 0;
    buf->write_index = readable;
}

/* ------------------------------------------------------------------ */
/* I/O                                                                */
/* ------------------------------------------------------------------ */

ssize_t buffer_read_fd(struct buffer *buf, int fd)
{
    /*
     * Use readv with two iovec segments:
     *   1) remaining writable space in the buffer
     *   2) a 64KB stack-based extra buffer
     *
     * This avoids having to pre-grow the buffer to an arbitrary size.
     * If the read spills into the extra buffer, we append it afterwards.
     */
    char extra_buf[65536];

    struct iovec vec[2];
    size_t writable = buffer_writable_bytes(buf);

    vec[0].iov_base = buf->data + buf->write_index;
    vec[0].iov_len  = writable;
    vec[1].iov_base = extra_buf;
    vec[1].iov_len  = sizeof(extra_buf);

    /* Use both segments only when the buffer has limited space. */
    int iovcnt = (writable < sizeof(extra_buf)) ? 2 : 1;

    ssize_t n = readv(fd, vec, iovcnt);
    if (n <= 0)
        return n;  /* 0 = EOF, -1 = error */

    if ((size_t)n <= writable) {
        buf->write_index += (size_t)n;
    } else {
        /* First segment filled; extra bytes landed in extra_buf. */
        buf->write_index = buf->capacity;
        if (buffer_append(buf, extra_buf, (size_t)n - writable) < 0)
            return -1;
    }
    return n;
}

ssize_t buffer_write_fd(struct buffer *buf, int fd)
{
    size_t readable = buffer_readable_bytes(buf);
    if (readable == 0)
        return 0;

    ssize_t n = write(fd, buf->data + buf->read_index, readable);
    if (n > 0)
        buffer_retrieve(buf, (size_t)n);
    return n;
}
