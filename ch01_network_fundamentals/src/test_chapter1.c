/*
 * test_chapter1.c - Automated verification tests for Chapter 1 concepts
 *
 * Compile: gcc -Wall -Wextra -g -o bin/test_chapter1 src/test_chapter1.c
 *
 * Tests:
 *   - Endianness detection consistency
 *   - Custom htons/htonl vs system implementations
 *   - IP address operations (subnet calculations)
 *   - IP-to-string and string-to-IP conversions
 *
 * Prints PASS/FAIL for each test with a summary at the end.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <arpa/inet.h>
#include <netinet/in.h>

/* ============================================================
 * Test framework
 * ============================================================ */
static int g_total   = 0;
static int g_passed  = 0;
static int g_failed  = 0;

#define TEST_ASSERT(cond, fmt, ...)                                      \
    do {                                                                  \
        g_total++;                                                        \
        if (cond) {                                                       \
            g_passed++;                                                   \
            printf("  [PASS] " fmt "\n", ##__VA_ARGS__);                  \
        } else {                                                          \
            g_failed++;                                                   \
            printf("  [FAIL] " fmt " (line %d)\n", ##__VA_ARGS__, __LINE__); \
        }                                                                 \
    } while (0)

/* ============================================================
 * Endianness detection (same logic as 01_endianness_detect.c)
 * ============================================================ */
static int detect_endian_union(void)
{
    union { uint32_t i; uint8_t c[4]; } u;
    u.i = 0x01020304;
    return (u.c[0] == 0x01);  /* 1 = big-endian, 0 = little-endian */
}

static int detect_endian_pointer(void)
{
    uint32_t val = 0x01020304;
    uint8_t *p = (uint8_t *)&val;
    return (*p == 0x01);
}

static void test_endianness(void)
{
    printf("\n=== Test: Endianness Detection ===\n");

    int r1 = detect_endian_union();
    int r2 = detect_endian_pointer();

    TEST_ASSERT(r1 == r2,
                "Union method and pointer method agree (both say %s-endian)",
                r1 ? "big" : "little");

    /* On x86/x86_64, we expect little-endian */
#if defined(__x86_64__) || defined(__i386__) || defined(_M_IX86) || defined(_M_X64)
    TEST_ASSERT(r1 == 0, "x86/x86_64 detected as little-endian");
#endif
}

/* ============================================================
 * Custom byte order conversion (same logic as 02_htons_htonl_impl.c)
 * ============================================================ */
static int is_big_endian(void)
{
    union { uint32_t i; uint8_t c[4]; } u = { .i = 1 };
    return (u.c[0] == 0);
}

static uint16_t my_htons(uint16_t val)
{
    if (is_big_endian()) return val;
    return (uint16_t)((val >> 8) | (val << 8));
}

static uint32_t my_htonl(uint32_t val)
{
    if (is_big_endian()) return val;
    return ((val & 0x000000FFU) << 24) |
           ((val & 0x0000FF00U) <<  8) |
           ((val & 0x00FF0000U) >>  8) |
           ((val & 0xFF000000U) >> 24);
}

static uint16_t my_ntohs(uint16_t val) { return my_htons(val); }
static uint32_t my_ntohl(uint32_t val) { return my_htonl(val); }

static void test_byte_order_conversion(void)
{
    printf("\n=== Test: Custom htons/htonl vs System ===\n");

    /* 16-bit test values */
    uint16_t test16[] = {
        0x0000, 0x0001, 0x00FF, 0x0100, 0x1234,
        0xABCD, 0xFF00, 0xFFFF, 0x1F90  /* 8080 in network order on LE */
    };
    int n16 = sizeof(test16) / sizeof(test16[0]);

    for (int i = 0; i < n16; i++) {
        TEST_ASSERT(my_htons(test16[i]) == htons(test16[i]),
                    "my_htons(0x%04X) == htons(0x%04X) [both = 0x%04X]",
                    test16[i], test16[i], htons(test16[i]));
    }

    for (int i = 0; i < n16; i++) {
        TEST_ASSERT(my_ntohs(test16[i]) == ntohs(test16[i]),
                    "my_ntohs(0x%04X) == ntohs(0x%04X) [both = 0x%04X]",
                    test16[i], test16[i], ntohs(test16[i]));
    }

    /* 32-bit test values */
    uint32_t test32[] = {
        0x00000000, 0x00000001, 0x01020304, 0xDEADBEEF,
        0xFF000000, 0x000000FF, 0xFFFFFFFF, 0x0A000001,  /* 10.0.0.1 */
        0xC0A80164  /* 192.168.1.100 */
    };
    int n32 = sizeof(test32) / sizeof(test32[0]);

    for (int i = 0; i < n32; i++) {
        TEST_ASSERT(my_htonl(test32[i]) == htonl(test32[i]),
                    "my_htonl(0x%08X) == htonl(0x%08X) [both = 0x%08X]",
                    test32[i], test32[i], htonl(test32[i]));
    }

    for (int i = 0; i < n32; i++) {
        TEST_ASSERT(my_ntohl(test32[i]) == ntohl(test32[i]),
                    "my_ntohl(0x%08X) == ntohl(0x%08X) [both = 0x%08X]",
                    test32[i], test32[i], ntohl(test32[i]));
    }

    /* Roundtrip tests */
    printf("\n  --- Roundtrip tests ---\n");
    for (int i = 0; i < n32; i++) {
        TEST_ASSERT(my_ntohl(my_htonl(test32[i])) == test32[i],
                    "ntohl(htonl(0x%08X)) == 0x%08X (roundtrip)",
                    test32[i], test32[i]);
    }
    for (int i = 0; i < n16; i++) {
        TEST_ASSERT(my_ntohs(my_htons(test16[i])) == test16[i],
                    "ntohs(htons(0x%04X)) == 0x%04X (roundtrip)",
                    test16[i], test16[i]);
    }
}

/* ============================================================
 * IP address operations (same logic as 03_ip_address_ops.c)
 * ============================================================ */

static uint32_t calc_network_addr(uint32_t ip_net, int prefix)
{
    uint32_t mask = (prefix == 0) ? 0 : htonl(0xFFFFFFFFU << (32 - prefix));
    return ip_net & mask;
}

static uint32_t calc_broadcast_addr(uint32_t ip_net, int prefix)
{
    uint32_t mask = (prefix == 0) ? 0 : htonl(0xFFFFFFFFU << (32 - prefix));
    return ip_net | ~mask;
}

static uint32_t calc_host_count(int prefix)
{
    if (prefix >= 32) return 0;
    if (prefix == 31) return 2;
    if (prefix == 0) return 0xFFFFFFFEU; /* 2^32 - 2, avoid UB from 1U << 32 */
    return (1U << (32 - prefix)) - 2;
}

static int ip_in_subnet(uint32_t ip_net, uint32_t subnet_net, int prefix)
{
    return calc_network_addr(ip_net, prefix) == calc_network_addr(subnet_net, prefix);
}

/* Helper to convert string to network-order IP */
static uint32_t str_to_ip(const char *s)
{
    struct in_addr addr;
    inet_pton(AF_INET, s, &addr);
    return addr.s_addr;
}

static void test_ip_conversion(void)
{
    printf("\n=== Test: IP Address Conversion ===\n");

    /* inet_pton / inet_ntop roundtrip */
    const char *test_ips[] = {
        "0.0.0.0", "127.0.0.1", "192.168.1.100",
        "10.0.0.1", "255.255.255.255", "172.16.5.200"
    };
    int nips = sizeof(test_ips) / sizeof(test_ips[0]);

    for (int i = 0; i < nips; i++) {
        struct in_addr addr;
        int ret = inet_pton(AF_INET, test_ips[i], &addr);
        TEST_ASSERT(ret == 1, "inet_pton(\"%s\") succeeds", test_ips[i]);

        char buf[INET_ADDRSTRLEN];
        const char *result = inet_ntop(AF_INET, &addr, buf, sizeof(buf));
        TEST_ASSERT(result != NULL && strcmp(buf, test_ips[i]) == 0,
                    "inet_ntop roundtrip: \"%s\" -> binary -> \"%s\"",
                    test_ips[i], buf);
    }

    /* Invalid addresses should fail */
    struct in_addr tmp;
    TEST_ASSERT(inet_pton(AF_INET, "999.999.999.999", &tmp) == 0,
                "inet_pton(\"999.999.999.999\") returns 0 (invalid)");
    TEST_ASSERT(inet_pton(AF_INET, "not_an_ip", &tmp) == 0,
                "inet_pton(\"not_an_ip\") returns 0 (invalid)");
    TEST_ASSERT(inet_pton(AF_INET, "", &tmp) == 0,
                "inet_pton(\"\") returns 0 (invalid)");
}

static void test_subnet_calculations(void)
{
    printf("\n=== Test: Subnet Calculations ===\n");

    /* Test case: 192.168.1.130/25 */
    {
        uint32_t ip = str_to_ip("192.168.1.130");
        uint32_t expected_net = str_to_ip("192.168.1.128");
        uint32_t expected_bcast = str_to_ip("192.168.1.255");

        TEST_ASSERT(calc_network_addr(ip, 25) == expected_net,
                    "192.168.1.130/25 -> network = 192.168.1.128");
        TEST_ASSERT(calc_broadcast_addr(ip, 25) == expected_bcast,
                    "192.168.1.130/25 -> broadcast = 192.168.1.255");
        TEST_ASSERT(calc_host_count(25) == 126,
                    "192.168.1.130/25 -> host count = 126");
    }

    /* Test case: 10.0.0.1/8 */
    {
        uint32_t ip = str_to_ip("10.0.0.1");
        uint32_t expected_net = str_to_ip("10.0.0.0");
        uint32_t expected_bcast = str_to_ip("10.255.255.255");

        TEST_ASSERT(calc_network_addr(ip, 8) == expected_net,
                    "10.0.0.1/8 -> network = 10.0.0.0");
        TEST_ASSERT(calc_broadcast_addr(ip, 8) == expected_bcast,
                    "10.0.0.1/8 -> broadcast = 10.255.255.255");
        TEST_ASSERT(calc_host_count(8) == 16777214,
                    "10.0.0.1/8 -> host count = 16777214");
    }

    /* Test case: 172.16.5.200/20 */
    {
        uint32_t ip = str_to_ip("172.16.5.200");
        uint32_t expected_net = str_to_ip("172.16.0.0");
        uint32_t expected_bcast = str_to_ip("172.16.15.255");

        TEST_ASSERT(calc_network_addr(ip, 20) == expected_net,
                    "172.16.5.200/20 -> network = 172.16.0.0");
        TEST_ASSERT(calc_broadcast_addr(ip, 20) == expected_bcast,
                    "172.16.5.200/20 -> broadcast = 172.16.15.255");
        TEST_ASSERT(calc_host_count(20) == 4094,
                    "172.16.5.200/20 -> host count = 4094");
    }

    /* Test case: 192.168.100.50/24 */
    {
        uint32_t ip = str_to_ip("192.168.100.50");
        uint32_t expected_net = str_to_ip("192.168.100.0");
        uint32_t expected_bcast = str_to_ip("192.168.100.255");

        TEST_ASSERT(calc_network_addr(ip, 24) == expected_net,
                    "192.168.100.50/24 -> network = 192.168.100.0");
        TEST_ASSERT(calc_broadcast_addr(ip, 24) == expected_bcast,
                    "192.168.100.50/24 -> broadcast = 192.168.100.255");
        TEST_ASSERT(calc_host_count(24) == 254,
                    "192.168.100.50/24 -> host count = 254");
    }

    /* Edge cases */
    TEST_ASSERT(calc_host_count(32) == 0,   "/32 -> host count = 0");
    TEST_ASSERT(calc_host_count(31) == 2,   "/31 -> host count = 2 (point-to-point)");
    TEST_ASSERT(calc_host_count(0) == 4294967294U, "/0 -> host count = 4294967294");
}

static void test_subnet_membership(void)
{
    printf("\n=== Test: Subnet Membership ===\n");

    struct {
        const char *ip;
        const char *subnet;
        int prefix;
        int expected;  /* 1 = in subnet, 0 = not in subnet */
    } tests[] = {
        {"192.168.1.100", "192.168.1.0",   24, 1},
        {"192.168.2.100", "192.168.1.0",   24, 0},
        {"10.1.2.3",      "10.0.0.0",       8, 1},
        {"11.0.0.1",      "10.0.0.0",       8, 0},
        {"172.16.15.255", "172.16.0.0",    12, 1},
        {"172.32.0.1",    "172.16.0.0",    12, 0},
        {"192.168.1.200", "192.168.1.128", 25, 1},
        {"192.168.1.100", "192.168.1.128", 25, 0},
        {"192.168.1.129", "192.168.1.128", 25, 1},
        {"192.168.1.127", "192.168.1.128", 25, 0},
    };
    int n = sizeof(tests) / sizeof(tests[0]);

    for (int i = 0; i < n; i++) {
        uint32_t ip = str_to_ip(tests[i].ip);
        uint32_t subnet = str_to_ip(tests[i].subnet);
        int result = ip_in_subnet(ip, subnet, tests[i].prefix);

        TEST_ASSERT(result == tests[i].expected,
                    "%s in %s/%d ? %s (expected %s)",
                    tests[i].ip, tests[i].subnet, tests[i].prefix,
                    result ? "YES" : "NO",
                    tests[i].expected ? "YES" : "NO");
    }
}

/* ============================================================
 * Main
 * ============================================================ */
int main(void)
{
    printf("========================================\n");
    printf("  Chapter 1 - Automated Tests\n");
    printf("========================================\n");

    test_endianness();
    test_byte_order_conversion();
    test_ip_conversion();
    test_subnet_calculations();
    test_subnet_membership();

    /* Summary */
    printf("\n========================================\n");
    printf("  Test Summary\n");
    printf("========================================\n");
    printf("  Total:  %d\n", g_total);
    printf("  Passed: %d\n", g_passed);
    printf("  Failed: %d\n", g_failed);
    printf("  Result: %s\n", (g_failed == 0) ? "ALL PASSED" : "SOME FAILED");
    printf("========================================\n");

    return (g_failed == 0) ? 0 : 1;
}
