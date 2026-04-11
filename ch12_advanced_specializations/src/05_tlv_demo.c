/*
 * 05_tlv_demo.c - Demonstrate TLV encoding and decoding
 *
 * Encodes various data types using TLV format, displays the binary
 * representation, then decodes and verifies the values.
 *
 * Usage: ./tlv_demo
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "tlv.h"

/* Type IDs for our demo fields */
#define TYPE_USER_ID   0x0001
#define TYPE_USERNAME  0x0002
#define TYPE_AGE       0x0003
#define TYPE_EMAIL     0x0004

/* ------------------------------------------------------------------ */
/* Print a buffer as hex bytes                                        */
/* ------------------------------------------------------------------ */
static void hex_dump(const uint8_t *data, int len, const char *label)
{
    printf("%s (%d bytes):\n  ", label, len);
    for (int i = 0; i < len; i++) {
        printf("%02X ", data[i]);
        if ((i + 1) % 16 == 0 && i + 1 < len)
            printf("\n  ");
    }
    printf("\n");
}

/* ------------------------------------------------------------------ */
/* Demo: encode multiple TLV fields into a buffer                     */
/* ------------------------------------------------------------------ */
static int encode_demo(uint8_t *buffer, size_t buf_size)
{
    int offset = 0;
    int written;

    printf("=== TLV Encoding Demo ===\n\n");

    /* Encode user_id = 1001 */
    written = tlv_encode_uint32(TYPE_USER_ID, 1001,
                                buffer + offset, buf_size - offset);
    if (written < 0) {
        fprintf(stderr, "Failed to encode user_id\n");
        return -1;
    }
    printf("Encoded user_id=1001 (type=0x%04X, %d bytes)\n",
           TYPE_USER_ID, written);
    hex_dump(buffer + offset, written, "  TLV");
    offset += written;

    /* Encode username = "Alice" */
    written = tlv_encode_string(TYPE_USERNAME, "Alice",
                                buffer + offset, buf_size - offset);
    if (written < 0) {
        fprintf(stderr, "Failed to encode username\n");
        return -1;
    }
    printf("Encoded username=\"Alice\" (type=0x%04X, %d bytes)\n",
           TYPE_USERNAME, written);
    hex_dump(buffer + offset, written, "  TLV");
    offset += written;

    /* Encode age = 25 */
    written = tlv_encode_uint32(TYPE_AGE, 25,
                                buffer + offset, buf_size - offset);
    if (written < 0) {
        fprintf(stderr, "Failed to encode age\n");
        return -1;
    }
    printf("Encoded age=25 (type=0x%04X, %d bytes)\n",
           TYPE_AGE, written);
    hex_dump(buffer + offset, written, "  TLV");
    offset += written;

    /* Encode email = "alice@example.com" */
    written = tlv_encode_string(TYPE_EMAIL, "alice@example.com",
                                buffer + offset, buf_size - offset);
    if (written < 0) {
        fprintf(stderr, "Failed to encode email\n");
        return -1;
    }
    printf("Encoded email=\"alice@example.com\" (type=0x%04X, %d bytes)\n",
           TYPE_EMAIL, written);
    hex_dump(buffer + offset, written, "  TLV");
    offset += written;

    printf("\n");
    hex_dump(buffer, offset, "Complete TLV buffer");
    printf("\n");

    return offset;
}

/* ------------------------------------------------------------------ */
/* Demo: decode TLV fields from a buffer                              */
/* ------------------------------------------------------------------ */
static void decode_demo(const uint8_t *buffer, int total_len)
{
    printf("=== TLV Decoding Demo ===\n\n");

    int offset = 0;
    int field_num = 0;

    while (offset < total_len) {
        struct tlv_field field;
        int consumed = tlv_decode(buffer + offset, total_len - offset, &field);
        if (consumed < 0) {
            fprintf(stderr, "Failed to decode TLV at offset %d\n", offset);
            return;
        }

        field_num++;
        printf("Field #%d: type=0x%04X, length=%u\n",
               field_num, field.type, field.length);

        /* Decode based on type */
        switch (field.type) {
        case TYPE_USER_ID: {
            uint32_t value;
            if (tlv_decode_uint32(&field, &value) == 0) {
                printf("  -> user_id = %u\n", value);
            }
            break;
        }
        case TYPE_USERNAME: {
            char str[256];
            if (tlv_decode_string(&field, str, sizeof(str)) == 0) {
                printf("  -> username = \"%s\"\n", str);
            }
            break;
        }
        case TYPE_AGE: {
            uint32_t value;
            if (tlv_decode_uint32(&field, &value) == 0) {
                printf("  -> age = %u\n", value);
            }
            break;
        }
        case TYPE_EMAIL: {
            char str[256];
            if (tlv_decode_string(&field, str, sizeof(str)) == 0) {
                printf("  -> email = \"%s\"\n", str);
            }
            break;
        }
        default:
            printf("  -> (unknown type, skipping)\n");
            break;
        }

        offset += consumed;
    }

    printf("\nDecoded %d fields from %d bytes\n", field_num, total_len);
}

/* ------------------------------------------------------------------ */
/* Main                                                               */
/* ------------------------------------------------------------------ */
int main(void)
{
    uint8_t buffer[1024];

    /* Encode */
    int total_len = encode_demo(buffer, sizeof(buffer));
    if (total_len < 0) {
        fprintf(stderr, "Encoding failed\n");
        return EXIT_FAILURE;
    }

    printf("========================================\n\n");

    /* Decode */
    decode_demo(buffer, total_len);

    printf("\n========================================\n");
    printf("TLV demo complete.\n");

    return EXIT_SUCCESS;
}
