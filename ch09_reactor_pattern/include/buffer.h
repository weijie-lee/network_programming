/**
 * buffer.h - Dynamic read/write buffer for network I/O
 *
 * Layout:
 *   +-------------------+------------------+------------------+
 *   |  consumed (free)  |  readable data   |  writable space  |
 *   +-------------------+------------------+------------------+
 *   0              read_index         write_index          capacity
 */

#ifndef MINI_REACTOR_BUFFER_H
#define MINI_REACTOR_BUFFER_H

#include <stddef.h>
#include <sys/types.h>

#define BUFFER_INITIAL_CAPACITY 1024

struct buffer {
    char   *data;
    size_t  read_index;
    size_t  write_index;
    size_t  capacity;
};

/* Initialize buffer with given initial capacity. Returns 0 on success, -1 on failure. */
int buffer_init(struct buffer *buf, size_t initial_capacity);

/* Free internal storage. */
void buffer_destroy(struct buffer *buf);

/* Number of bytes available for reading. */
size_t buffer_readable_bytes(const struct buffer *buf);

/* Number of bytes available for writing without reallocation. */
size_t buffer_writable_bytes(const struct buffer *buf);

/* Pointer to the first readable byte. */
char *buffer_read_ptr(const struct buffer *buf);

/* Pointer to the first writable position. */
char *buffer_write_ptr(const struct buffer *buf);

/* Append data to the buffer. Auto-grows if needed. Returns 0 on success, -1 on failure. */
int buffer_append(struct buffer *buf, const char *data, size_t len);

/* Advance read_index by len bytes. */
void buffer_retrieve(struct buffer *buf, size_t len);

/* Reset both indices to 0 (discard all data). */
void buffer_retrieve_all(struct buffer *buf);

/**
 * Read from fd into buffer using readv for efficiency.
 * Uses a stack-based extra buffer (64KB) so the main buffer need not be pre-grown.
 * Returns bytes read, 0 on EOF, -1 on error (errno set).
 */
ssize_t buffer_read_fd(struct buffer *buf, int fd);

/**
 * Write readable data from buffer to fd.
 * Returns bytes written, or -1 on error (errno set).
 */
ssize_t buffer_write_fd(struct buffer *buf, int fd);

/* Move unread data to the front of the buffer, reclaiming consumed space. */
void buffer_compact(struct buffer *buf);

#endif /* MINI_REACTOR_BUFFER_H */
