/*
 * 02_htons_htonl_impl.c - Hand-written implementations of byte order conversion
 *
 * Compile: gcc -Wall -Wextra -g -o bin/02_htons_htonl_impl src/02_htons_htonl_impl.c
 *
 * Implements htons, htonl, ntohs, ntohl from scratch using bit shifting,
 * then compares the results against the system's standard library versions.
 */

#include <stdio.h>
#include <stdint.h>
#include <arpa/inet.h>  /* system htons/htonl/ntohs/ntohl */
#include <string.h>

/* --------------------------------------------------------
 * Detect system endianness at runtime
 * Returns 1 if big-endian, 0 if little-endian
 * -------------------------------------------------------- */
static int is_big_endian(void)
{
    union {
        uint32_t i;
        uint8_t  c[4];
    } test = { .i = 1 };
    return (test.c[0] == 0);
}

/* --------------------------------------------------------
 * Custom htons: host to network byte order (16-bit)
 *
 * Network byte order = big-endian.
 * If host is already big-endian, no conversion needed.
 * If host is little-endian, swap the two bytes.
 *
 * Bit shift approach for 16-bit swap:
 *   result = (val >> 8) | (val << 8)
 *
 * Example: val = 0xAABB
 *   val >> 8  = 0x00AA
 *   val << 8  = 0xBB00  (only lower 16 bits matter)
 *   OR        = 0xBBAA
 * -------------------------------------------------------- */
static uint16_t my_htons(uint16_t val)
{
    if (is_big_endian())
        return val;
    return (uint16_t)((val >> 8) | (val << 8));
}

/* --------------------------------------------------------
 * Custom htonl: host to network byte order (32-bit)
 *
 * Bit shift approach for 32-bit swap:
 *   Reverse all 4 bytes using shifts and masks.
 *
 * Example: val = 0x01020304
 *   byte0 = (val >> 24) & 0xFF = 0x01 -> position 0 (shift left 0)
 *   byte1 = (val >> 16) & 0xFF = 0x02 -> position 1 (shift left 8)
 *   byte2 = (val >>  8) & 0xFF = 0x03 -> position 2 (shift left 16)
 *   byte3 = (val >>  0) & 0xFF = 0x04 -> position 3 (shift left 24)
 *   result = (byte3 << 24) | (byte2 << 16) | (byte1 << 8) | byte0
 *          = 0x04030201
 * -------------------------------------------------------- */
static uint32_t my_htonl(uint32_t val)
{
    if (is_big_endian())
        return val;
    return ((val & 0x000000FFU) << 24) |
           ((val & 0x0000FF00U) <<  8) |
           ((val & 0x00FF0000U) >>  8) |
           ((val & 0xFF000000U) >> 24);
}

/* --------------------------------------------------------
 * Custom ntohs: network to host byte order (16-bit)
 *
 * The conversion is symmetric: swapping bytes is its own inverse.
 * ntohs is identical to htons in implementation.
 * -------------------------------------------------------- */
static uint16_t my_ntohs(uint16_t val)
{
    return my_htons(val);  /* swap is its own inverse */
}

/* --------------------------------------------------------
 * Custom ntohl: network to host byte order (32-bit)
 *
 * Same as htonl - the swap operation is its own inverse.
 * -------------------------------------------------------- */
static uint32_t my_ntohl(uint32_t val)
{
    return my_htonl(val);  /* swap is its own inverse */
}

/* --------------------------------------------------------
 * Helper: print binary representation of a 16-bit value
 * -------------------------------------------------------- */
static void print_bits16(uint16_t val)
{
    for (int i = 15; i >= 0; i--) {
        printf("%d", (val >> i) & 1);
        if (i == 8) printf(" ");
    }
}

/* --------------------------------------------------------
 * Helper: print binary representation of a 32-bit value
 * -------------------------------------------------------- */
static void print_bits32(uint32_t val)
{
    for (int i = 31; i >= 0; i--) {
        printf("%d", (val >> i) & 1);
        if (i % 8 == 0 && i > 0) printf(" ");
    }
}

/* --------------------------------------------------------
 * Test and compare a 16-bit conversion
 * -------------------------------------------------------- */
static int test_16bit(const char *name, uint16_t val,
                      uint16_t (*my_fn)(uint16_t),
                      uint16_t (*sys_fn)(uint16_t))
{
    uint16_t my_result  = my_fn(val);
    uint16_t sys_result = sys_fn(val);

    int pass = (my_result == sys_result);

    printf("  %s(0x%04X):\n", name, val);
    printf("    Input bits:  ");
    print_bits16(val);
    printf(" (0x%04X)\n", val);

    printf("    My result:   ");
    print_bits16(my_result);
    printf(" (0x%04X)\n", my_result);

    printf("    Sys result:  ");
    print_bits16(sys_result);
    printf(" (0x%04X)\n", sys_result);

    printf("    %s\n\n", pass ? "PASS" : "FAIL <<<");

    return pass;
}

/* --------------------------------------------------------
 * Test and compare a 32-bit conversion
 * -------------------------------------------------------- */
static int test_32bit(const char *name, uint32_t val,
                      uint32_t (*my_fn)(uint32_t),
                      uint32_t (*sys_fn)(uint32_t))
{
    uint32_t my_result  = my_fn(val);
    uint32_t sys_result = sys_fn(val);

    int pass = (my_result == sys_result);

    printf("  %s(0x%08X):\n", name, val);
    printf("    Input bits:  ");
    print_bits32(val);
    printf("\n");

    printf("    My result:   ");
    print_bits32(my_result);
    printf(" (0x%08X)\n", my_result);

    printf("    Sys result:  ");
    print_bits32(sys_result);
    printf(" (0x%08X)\n", sys_result);

    printf("    %s\n\n", pass ? "PASS" : "FAIL <<<");

    return pass;
}

int main(void)
{
    int total_tests = 0;
    int passed = 0;

    printf("========================================\n");
    printf("  Byte Order Conversion Demo\n");
    printf("========================================\n\n");

    printf("System endianness: %s-Endian\n\n",
           is_big_endian() ? "Big" : "Little");

    /* --- 16-bit htons tests --- */
    printf("--- htons (Host to Network Short, 16-bit) ---\n\n");

    uint16_t test16[] = {0x0000, 0x0001, 0x1234, 0xABCD, 0xFF00, 0x00FF, 0xFFFF};
    int n16 = sizeof(test16) / sizeof(test16[0]);

    for (int i = 0; i < n16; i++) {
        total_tests++;
        if (test_16bit("htons", test16[i], my_htons, htons))
            passed++;
    }

    /* --- 16-bit ntohs tests --- */
    printf("--- ntohs (Network to Host Short, 16-bit) ---\n\n");

    for (int i = 0; i < n16; i++) {
        total_tests++;
        if (test_16bit("ntohs", test16[i], my_ntohs, ntohs))
            passed++;
    }

    /* --- 32-bit htonl tests --- */
    printf("--- htonl (Host to Network Long, 32-bit) ---\n\n");

    uint32_t test32[] = {0x00000000, 0x00000001, 0x01020304,
                         0xDEADBEEF, 0xFF000000, 0x000000FF, 0xFFFFFFFF};
    int n32 = sizeof(test32) / sizeof(test32[0]);

    for (int i = 0; i < n32; i++) {
        total_tests++;
        if (test_32bit("htonl", test32[i], my_htonl, htonl))
            passed++;
    }

    /* --- 32-bit ntohl tests --- */
    printf("--- ntohl (Network to Host Long, 32-bit) ---\n\n");

    for (int i = 0; i < n32; i++) {
        total_tests++;
        if (test_32bit("ntohl", test32[i], my_ntohl, ntohl))
            passed++;
    }

    /* --- Roundtrip test --- */
    printf("--- Roundtrip test: ntohl(htonl(x)) == x ---\n\n");

    for (int i = 0; i < n32; i++) {
        uint32_t roundtrip = my_ntohl(my_htonl(test32[i]));
        int pass = (roundtrip == test32[i]);
        printf("  ntohl(htonl(0x%08X)) = 0x%08X  %s\n",
               test32[i], roundtrip, pass ? "PASS" : "FAIL <<<");
        total_tests++;
        if (pass) passed++;
    }

    /* --- Summary --- */
    printf("\n========================================\n");
    printf("  Results: %d/%d tests passed\n", passed, total_tests);
    printf("========================================\n");

    return (passed == total_tests) ? 0 : 1;
}
