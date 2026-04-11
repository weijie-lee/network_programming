/*
 * tlv.h - TLV (Type-Length-Value) encoding/decoding library
 *
 * TLV format:
 *   +--------+--------+------------------+
 *   | Type   | Length | Value            |
 *   | 2 bytes| 2 bytes| Length bytes      |
 *   +--------+--------+------------------+
 *
 * All multi-byte fields are stored in network byte order (big-endian).
 */

#ifndef TLV_H
#define TLV_H

#include <stdint.h>
#include <stddef.h>

/* TLV header size: 2 (type) + 2 (length) = 4 bytes */
#define TLV_HEADER_SIZE 4

/* Maximum value length */
#define TLV_MAX_VALUE_LEN 65535

/* ------------------------------------------------------------------ */
/* TLV field structure                                                */
/* ------------------------------------------------------------------ */
struct tlv_field {
    uint16_t type;
    uint16_t length;
    uint8_t *value;      /* Points into the decode buffer (not owned) */
};

/* ------------------------------------------------------------------ */
/* Core encode/decode functions                                       */
/* ------------------------------------------------------------------ */

/*
 * Encode a TLV field into output_buffer.
 *
 * @param type          Field type identifier
 * @param value         Pointer to the value data
 * @param length        Length of the value data in bytes
 * @param output_buffer Output buffer (must have at least TLV_HEADER_SIZE + length bytes)
 * @param buf_size      Size of the output buffer
 * @return              Number of bytes written, or -1 on error
 */
int tlv_encode(uint16_t type, const void *value, uint16_t length,
               uint8_t *output_buffer, size_t buf_size);

/*
 * Decode one TLV field from input_buffer.
 *
 * @param input_buffer  Input buffer containing TLV data
 * @param input_len     Length of the input buffer
 * @param out_field     Output structure (value pointer will point into input_buffer)
 * @return              Number of bytes consumed, or -1 on error
 */
int tlv_decode(const uint8_t *input_buffer, size_t input_len,
               struct tlv_field *out_field);

/* ------------------------------------------------------------------ */
/* Convenience helpers for common types                               */
/* ------------------------------------------------------------------ */

/*
 * Encode a uint32_t value as a TLV field.
 *
 * @param type          Field type identifier
 * @param value         The uint32_t value to encode (stored in network byte order)
 * @param output_buffer Output buffer
 * @param buf_size      Size of the output buffer
 * @return              Number of bytes written, or -1 on error
 */
int tlv_encode_uint32(uint16_t type, uint32_t value,
                      uint8_t *output_buffer, size_t buf_size);

/*
 * Encode a string (without null terminator) as a TLV field.
 *
 * @param type          Field type identifier
 * @param str           Null-terminated string to encode
 * @param output_buffer Output buffer
 * @param buf_size      Size of the output buffer
 * @return              Number of bytes written, or -1 on error
 */
int tlv_encode_string(uint16_t type, const char *str,
                      uint8_t *output_buffer, size_t buf_size);

/*
 * Decode a uint32_t from a TLV field.
 *
 * @param field         TLV field to decode (must have length == 4)
 * @param out_value     Output value
 * @return              0 on success, -1 on error
 */
int tlv_decode_uint32(const struct tlv_field *field, uint32_t *out_value);

/*
 * Decode a string from a TLV field.
 * The output string will be null-terminated.
 *
 * @param field         TLV field to decode
 * @param out_str       Output string buffer
 * @param str_size      Size of the output buffer (must be >= field->length + 1)
 * @return              0 on success, -1 on error
 */
int tlv_decode_string(const struct tlv_field *field,
                      char *out_str, size_t str_size);

#endif /* TLV_H */
