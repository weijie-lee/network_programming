#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>
#include <sys/types.h>

/* ------------------------------------------------------------------ */
/*  Message format:                                                    */
/*    +--------------------+---------------------+                     */
/*    | length (4 bytes)   | payload (N bytes)   |                     */
/*    | network byte order |                     |                     */
/*    +--------------------+---------------------+                     */
/* ------------------------------------------------------------------ */

#define MAX_PAYLOAD_SIZE 65535

/* Message header: 4-byte payload length in network byte order */
struct msg_header {
    uint32_t length; /* network byte order, length of payload */
};

/*
 * send_n - send exactly n bytes, handling partial writes and EINTR.
 *
 * Returns n on success, -1 on error.
 */
ssize_t send_n(int fd, const void *buf, size_t n);

/*
 * recv_n - receive exactly n bytes, handling partial reads and EINTR.
 *
 * Returns n on success, 0 if peer disconnected, -1 on error.
 */
ssize_t recv_n(int fd, void *buf, size_t n);

/*
 * send_message - send a length-prefixed message.
 *
 * Packs a 4-byte network-order header followed by the payload.
 * Returns 0 on success, -1 on error.
 */
int send_message(int fd, const void *data, uint32_t len);

/*
 * recv_message - receive a length-prefixed message.
 *
 * Reads the 4-byte header, validates the length, then reads the payload
 * into buf. *out_len is set to the payload length on success.
 *
 * Returns:  1 on success (message received)
 *           0 if peer disconnected
 *          -1 on error (including payload too large for buf_size)
 */
int recv_message(int fd, void *buf, uint32_t buf_size, uint32_t *out_len);

#endif /* PROTOCOL_H */
