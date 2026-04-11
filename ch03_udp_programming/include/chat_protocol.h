/*
 * chat_protocol.h - UDP Chat Room Protocol Definition
 *
 * Defines the wire protocol for the UDP chat application.
 * All multi-byte fields are transmitted in network byte order.
 *
 * Packet layout:
 *   +----------+----------+------------------+-----------------+
 *   | msg_type | data_len |   sender_name    |     data        |
 *   |  1 byte  | 2 bytes  |    32 bytes      | data_len bytes  |
 *   +----------+----------+------------------+-----------------+
 */

#ifndef CHAT_PROTOCOL_H
#define CHAT_PROTOCOL_H

#include <stdint.h>
#include <arpa/inet.h>
#include <string.h>

/* Protocol constants */
#define MAX_NAME_LEN    32
#define MAX_MSG_LEN     1024
#define MAX_CLIENTS     32
#define CHAT_PORT       9900
#define HEADER_SIZE     (1 + 2 + MAX_NAME_LEN)  /* 35 bytes */
#define MAX_PACKET_SIZE (HEADER_SIZE + MAX_MSG_LEN)

/* Message types */
#define MSG_JOIN    1
#define MSG_LEAVE   2
#define MSG_CHAT    3

/*
 * Protocol header structure (host representation).
 * This is NOT sent directly on the wire; use pack/unpack functions.
 */
struct chat_header {
    uint8_t  msg_type;              /* MSG_JOIN, MSG_LEAVE, or MSG_CHAT */
    uint16_t data_len;              /* Length of the data payload */
    char     sender_name[MAX_NAME_LEN]; /* Null-terminated sender nickname */
};

/*
 * pack_chat_header - Serialize a chat_header into a byte buffer.
 *
 * @buf:  Output buffer, must be at least HEADER_SIZE bytes.
 * @hdr:  Pointer to the header to serialize.
 *
 * Returns the number of bytes written (always HEADER_SIZE).
 */
int pack_chat_header(uint8_t *buf, const struct chat_header *hdr);

/*
 * unpack_chat_header - Deserialize a byte buffer into a chat_header.
 *
 * @buf:  Input buffer, must be at least HEADER_SIZE bytes.
 * @hdr:  Pointer to the header to populate.
 *
 * Returns 0 on success, -1 if the buffer contains invalid data.
 */
int unpack_chat_header(const uint8_t *buf, struct chat_header *hdr);

/*
 * build_packet - Build a complete packet (header + data payload).
 *
 * @buf:         Output buffer, must be at least HEADER_SIZE + data_len bytes.
 * @msg_type:    Message type (MSG_JOIN, MSG_LEAVE, MSG_CHAT).
 * @sender_name: Null-terminated sender name.
 * @data:        Payload data (can be NULL if data_len is 0).
 * @data_len:    Length of the payload data.
 *
 * Returns the total packet size, or -1 on error.
 */
int build_packet(uint8_t *buf, uint8_t msg_type, const char *sender_name,
                 const void *data, uint16_t data_len);

/*
 * parse_packet - Parse a received packet into header and data pointer.
 *
 * @buf:       Input buffer containing the full packet.
 * @buf_len:   Total length of the received data.
 * @hdr:       Output: parsed header.
 * @data:      Output: pointer to the data portion within buf.
 * @data_len:  Output: length of the data portion.
 *
 * Returns 0 on success, -1 if the packet is malformed.
 */
int parse_packet(const uint8_t *buf, int buf_len, struct chat_header *hdr,
                 const uint8_t **data, uint16_t *data_len);

/*
 * msg_type_str - Return a human-readable string for a message type.
 */
const char *msg_type_str(uint8_t msg_type);

#endif /* CHAT_PROTOCOL_H */
