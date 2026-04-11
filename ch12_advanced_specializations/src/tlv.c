/*
 * tlv.c - TLV (Type-Length-Value) encoding/decoding implementation
 */

#include "tlv.h"
#include <string.h>
#include <arpa/inet.h>  /* htons, ntohs, htonl, ntohl */

/* ------------------------------------------------------------------ */
/* Core encode                                                        */
/* ------------------------------------------------------------------ */
int tlv_encode(uint16_t type, const void *value, uint16_t length,
               uint8_t *output_buffer, size_t buf_size)
{
    size_t total = TLV_HEADER_SIZE + length;

    if (!output_buffer || total > buf_size) {
        return -1;
    }

    /* Write type in network byte order */
    uint16_t net_type = htons(type);
    memcpy(output_buffer, &net_type, sizeof(net_type));

    /* Write length in network byte order */
    uint16_t net_len = htons(length);
    memcpy(output_buffer + 2, &net_len, sizeof(net_len));

    /* Write value */
    if (length > 0 && value != NULL) {
        memcpy(output_buffer + TLV_HEADER_SIZE, value, length);
    }

    return (int)total;
}

/* ------------------------------------------------------------------ */
/* Core decode                                                        */
/* ------------------------------------------------------------------ */
int tlv_decode(const uint8_t *input_buffer, size_t input_len,
               struct tlv_field *out_field)
{
    if (!input_buffer || !out_field) {
        return -1;
    }

    /* Need at least the header */
    if (input_len < TLV_HEADER_SIZE) {
        return -1;
    }

    /* Read type */
    uint16_t net_type;
    memcpy(&net_type, input_buffer, sizeof(net_type));
    out_field->type = ntohs(net_type);

    /* Read length */
    uint16_t net_len;
    memcpy(&net_len, input_buffer + 2, sizeof(net_len));
    out_field->length = ntohs(net_len);

    /* Verify that the full value is available */
    size_t total = TLV_HEADER_SIZE + out_field->length;
    if (total > input_len) {
        return -1;
    }

    /* Point value into the input buffer (zero-copy) */
    if (out_field->length > 0) {
        out_field->value = (uint8_t *)(input_buffer + TLV_HEADER_SIZE);
    } else {
        out_field->value = NULL;
    }

    return (int)total;
}

/* ------------------------------------------------------------------ */
/* Encode uint32                                                      */
/* ------------------------------------------------------------------ */
int tlv_encode_uint32(uint16_t type, uint32_t value,
                      uint8_t *output_buffer, size_t buf_size)
{
    uint32_t net_val = htonl(value);
    return tlv_encode(type, &net_val, sizeof(net_val),
                      output_buffer, buf_size);
}

/* ------------------------------------------------------------------ */
/* Encode string                                                      */
/* ------------------------------------------------------------------ */
int tlv_encode_string(uint16_t type, const char *str,
                      uint8_t *output_buffer, size_t buf_size)
{
    if (!str) {
        return tlv_encode(type, NULL, 0, output_buffer, buf_size);
    }

    size_t slen = strlen(str);
    if (slen > TLV_MAX_VALUE_LEN) {
        return -1;
    }

    return tlv_encode(type, str, (uint16_t)slen, output_buffer, buf_size);
}

/* ------------------------------------------------------------------ */
/* Decode uint32                                                      */
/* ------------------------------------------------------------------ */
int tlv_decode_uint32(const struct tlv_field *field, uint32_t *out_value)
{
    if (!field || !out_value) {
        return -1;
    }

    if (field->length != sizeof(uint32_t)) {
        return -1;
    }

    uint32_t net_val;
    memcpy(&net_val, field->value, sizeof(net_val));
    *out_value = ntohl(net_val);

    return 0;
}

/* ------------------------------------------------------------------ */
/* Decode string                                                      */
/* ------------------------------------------------------------------ */
int tlv_decode_string(const struct tlv_field *field,
                      char *out_str, size_t str_size)
{
    if (!field || !out_str || str_size == 0) {
        return -1;
    }

    /* Need room for the string plus null terminator */
    if (str_size < (size_t)(field->length + 1)) {
        return -1;
    }

    if (field->length > 0 && field->value != NULL) {
        memcpy(out_str, field->value, field->length);
    }
    out_str[field->length] = '\0';

    return 0;
}
