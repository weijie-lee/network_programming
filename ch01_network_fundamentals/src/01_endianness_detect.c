/*
 * 01_endianness_detect.c - Detect system byte order (endianness)
 *
 * Compile: gcc -Wall -Wextra -g -o bin/01_endianness_detect src/01_endianness_detect.c
 *
 * This program demonstrates two methods to detect whether the system
 * uses big-endian or little-endian byte order, and displays how a
 * multi-byte integer is laid out in memory.
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>

/* --------------------------------------------------------
 * Method 1: Union trick
 *
 * A union shares the same memory for all its members.
 * We write a 32-bit integer and then inspect its individual bytes.
 * -------------------------------------------------------- */
static int detect_endianness_union(void)
{
    union {
        uint32_t value;
        uint8_t  bytes[4];
    } test;

    test.value = 0x01020304;

    printf("=== Method 1: Union trick ===\n");
    printf("Stored value: 0x%08X\n", test.value);
    printf("Memory layout (low addr -> high addr):\n");
    printf("  byte[0]=0x%02X  byte[1]=0x%02X  byte[2]=0x%02X  byte[3]=0x%02X\n",
           test.bytes[0], test.bytes[1], test.bytes[2], test.bytes[3]);

    if (test.bytes[0] == 0x01) {
        printf("Result: Big-Endian (most significant byte at lowest address)\n\n");
        return 1;  /* big-endian */
    } else {
        printf("Result: Little-Endian (least significant byte at lowest address)\n\n");
        return 0;  /* little-endian */
    }
}

/* --------------------------------------------------------
 * Method 2: Pointer casting
 *
 * Cast the address of a 32-bit integer to a byte pointer,
 * then examine the first byte (lowest address).
 * -------------------------------------------------------- */
static int detect_endianness_pointer(void)
{
    uint32_t value = 0x01020304;
    uint8_t *ptr = (uint8_t *)&value;

    printf("=== Method 2: Pointer casting ===\n");
    printf("Stored value: 0x%08X\n", value);
    printf("Memory layout (low addr -> high addr):\n");
    printf("  *(ptr+0)=0x%02X  *(ptr+1)=0x%02X  *(ptr+2)=0x%02X  *(ptr+3)=0x%02X\n",
           ptr[0], ptr[1], ptr[2], ptr[3]);

    if (ptr[0] == 0x01) {
        printf("Result: Big-Endian\n\n");
        return 1;
    } else {
        printf("Result: Little-Endian\n\n");
        return 0;
    }
}

/* --------------------------------------------------------
 * Display detailed byte-by-byte memory view of a value
 * -------------------------------------------------------- */
static void display_memory(const char *label, const void *addr, size_t size)
{
    const uint8_t *p = (const uint8_t *)addr;

    printf("  %s: ", label);
    for (size_t i = 0; i < size; i++) {
        printf("[addr+%zu]=0x%02X ", i, p[i]);
    }
    printf("\n");
}

int main(void)
{
    printf("========================================\n");
    printf("  Endianness Detection Demo\n");
    printf("========================================\n\n");

    /* Run both detection methods */
    int result1 = detect_endianness_union();
    int result2 = detect_endianness_pointer();

    /* Both methods should agree */
    if (result1 == result2) {
        printf("Both methods agree: %s-Endian\n\n",
               result1 ? "Big" : "Little");
    } else {
        printf("WARNING: Methods disagree! (should not happen)\n\n");
    }

    /* Display various data types in memory */
    printf("=== Memory Layout Examples ===\n\n");

    uint16_t val16 = 0xABCD;
    uint32_t val32 = 0x01020304;
    uint64_t val64 = 0x0102030405060708ULL;

    printf("uint16_t 0xABCD:\n");
    display_memory("bytes", &val16, sizeof(val16));
    if (result1 == 0)
        printf("  (Little-Endian: 0xCD at low addr, 0xAB at high addr)\n");
    else
        printf("  (Big-Endian: 0xAB at low addr, 0xCD at high addr)\n");

    printf("\nuint32_t 0x01020304:\n");
    display_memory("bytes", &val32, sizeof(val32));
    if (result1 == 0)
        printf("  (Little-Endian: 0x04 at low addr, 0x01 at high addr)\n");
    else
        printf("  (Big-Endian: 0x01 at low addr, 0x04 at high addr)\n");

    printf("\nuint64_t 0x0102030405060708:\n");
    display_memory("bytes", &val64, sizeof(val64));

    /* Show why byte order matters for network programming */
    printf("\n=== Why This Matters ===\n");
    printf("Network byte order is Big-Endian.\n");
    printf("If your system is Little-Endian, you must convert multi-byte\n");
    printf("values (ports, IP addresses) before sending over the network.\n");
    printf("Use htons()/htonl() for host-to-network conversion.\n");
    printf("Use ntohs()/ntohl() for network-to-host conversion.\n");

    return 0;
}
