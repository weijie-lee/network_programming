/*
 * chat_protocol.c - UDP Chat Room Protocol Implementation
 *
 * Implements serialization/deserialization of the chat protocol.
 * All multi-byte fields are converted between host and network byte order.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>

#include "chat_protocol.h"

/*
 * pack_chat_header - Serialize header to wire format.
 *
 * Wire layout:
 *   Byte 0:       msg_type  (1 byte, no conversion needed)
 *   Bytes 1-2:    data_len  (2 bytes, network byte order)
 *   Bytes 3-34:   sender_name (32 bytes, null-padded)
 */
int pack_chat_header(uint8_t *buf, const struct chat_header *hdr)
{
    if (!buf || !hdr)
        return -1;

    buf[0] = hdr->msg_type;

    /* Store data_len in network byte order */
    uint16_t net_len = htons(hdr->data_len);
    memcpy(buf + 1, &net_len, sizeof(net_len));

    /* Copy sender name, zero-pad the rest */
    memset(buf + 3, 0, MAX_NAME_LEN);
    strncpy((char *)(buf + 3), hdr->sender_name, MAX_NAME_LEN - 1);

    return HEADER_SIZE;
}

/*
 * unpack_chat_header - Deserialize wire format to header struct.
 */
int unpack_chat_header(const uint8_t *buf, struct chat_header *hdr)
{
    if (!buf || !hdr)
        return -1;

    hdr->msg_type = buf[0];

    /* Read data_len and convert from network byte order */
    uint16_t net_len;
    memcpy(&net_len, buf + 1, sizeof(net_len));
    hdr->data_len = ntohs(net_len);

    /* Copy sender name, ensure null termination */
    memset(hdr->sender_name, 0, MAX_NAME_LEN);
    memcpy(hdr->sender_name, buf + 3, MAX_NAME_LEN - 1);
    hdr->sender_name[MAX_NAME_LEN - 1] = '\0';

    /* Validate message type */
    if (hdr->msg_type != MSG_JOIN &&
        hdr->msg_type != MSG_LEAVE &&
        hdr->msg_type != MSG_CHAT) {
        return -1;
    }

    /* Validate data length */
    if (hdr->data_len > MAX_MSG_LEN)
        return -1;

    return 0;
}

/*
 * build_packet - Construct a complete protocol packet.
 */
int build_packet(uint8_t *buf, uint8_t msg_type, const char *sender_name,
                 const void *data, uint16_t data_len)
{
    if (!buf || !sender_name)
        return -1;

    if (data_len > MAX_MSG_LEN)
        return -1;

    if (data_len > 0 && !data)
        return -1;

    struct chat_header hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.msg_type = msg_type;
    hdr.data_len = data_len;
    strncpy(hdr.sender_name, sender_name, MAX_NAME_LEN - 1);
    hdr.sender_name[MAX_NAME_LEN - 1] = '\0';

    /* Pack the header */
    int hdr_len = pack_chat_header(buf, &hdr);
    if (hdr_len < 0)
        return -1;

    /* Copy the data payload */
    if (data_len > 0)
        memcpy(buf + hdr_len, data, data_len);

    return hdr_len + data_len;
}

/*
 * parse_packet - Parse a received packet into header + data.
 */
int parse_packet(const uint8_t *buf, int buf_len, struct chat_header *hdr,
                 const uint8_t **data, uint16_t *data_len)
{
    if (!buf || !hdr || !data || !data_len)
        return -1;

    /* Minimum packet size is the header */
    if (buf_len < HEADER_SIZE)
        return -1;

    /* Unpack the header */
    if (unpack_chat_header(buf, hdr) < 0)
        return -1;

    /* Validate that the declared data_len matches the actual packet size */
    int expected_size = HEADER_SIZE + hdr->data_len;
    if (buf_len < expected_size)
        return -1;

    /* Point to the data portion */
    *data = buf + HEADER_SIZE;
    *data_len = hdr->data_len;

    return 0;
}

/*
 * msg_type_str - Return a string representation of a message type.
 */
const char *msg_type_str(uint8_t msg_type)
{
    switch (msg_type) {
    case MSG_JOIN:  return "JOIN";
    case MSG_LEAVE: return "LEAVE";
    case MSG_CHAT:  return "CHAT";
    default:        return "UNKNOWN";
    }
}
