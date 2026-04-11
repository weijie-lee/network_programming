/*
 * 03_ip_address_ops.c - IP address conversion and subnet operations
 *
 * Compile: gcc -Wall -Wextra -g -o bin/03_ip_address_ops src/03_ip_address_ops.c
 *
 * Demonstrates:
 *   - inet_pton / inet_ntop (modern, recommended)
 *   - inet_addr / inet_ntoa (legacy, and why inet_ntoa is dangerous)
 *   - Subnet calculations: network address, broadcast address, host count
 *   - Checking if an IP belongs to a given subnet
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <arpa/inet.h>
#include <netinet/in.h>

/* ============================================================
 * Section 1: Modern API - inet_pton / inet_ntop
 *
 * inet_pton: "presentation to numeric"
 *   - Converts a human-readable IP string to binary form
 *   - Supports both IPv4 (AF_INET) and IPv6 (AF_INET6)
 *   - Returns 1 on success, 0 if invalid format, -1 on error
 *
 * inet_ntop: "numeric to presentation"
 *   - Converts binary IP to human-readable string
 *   - Thread-safe (caller provides the buffer)
 *   - Returns pointer to buffer on success, NULL on error
 * ============================================================ */
static void demo_inet_pton_ntop(void)
{
    printf("=== Section 1: inet_pton / inet_ntop (Modern API) ===\n\n");

    /* --- IPv4 --- */
    const char *ipv4_str = "192.168.1.100";
    struct in_addr ipv4_addr;

    printf("[IPv4]\n");
    if (inet_pton(AF_INET, ipv4_str, &ipv4_addr) == 1) {
        printf("  inet_pton(\"%s\") -> binary: 0x%08X (network byte order)\n",
               ipv4_str, ipv4_addr.s_addr);

        /* Convert back to string */
        char buf[INET_ADDRSTRLEN];
        const char *result = inet_ntop(AF_INET, &ipv4_addr, buf, sizeof(buf));
        if (result)
            printf("  inet_ntop() -> \"%s\"\n", buf);
    }

    /* --- IPv6 --- */
    const char *ipv6_str = "::1";
    struct in6_addr ipv6_addr;

    printf("\n[IPv6]\n");
    if (inet_pton(AF_INET6, ipv6_str, &ipv6_addr) == 1) {
        printf("  inet_pton(\"%s\") -> binary: ", ipv6_str);
        for (int i = 0; i < 16; i++)
            printf("%02X", ipv6_addr.s6_addr[i]);
        printf("\n");

        char buf6[INET6_ADDRSTRLEN];
        const char *result = inet_ntop(AF_INET6, &ipv6_addr, buf6, sizeof(buf6));
        if (result)
            printf("  inet_ntop() -> \"%s\"\n", buf6);
    }

    /* --- Error handling --- */
    printf("\n[Error cases]\n");
    struct in_addr tmp;
    int ret = inet_pton(AF_INET, "999.999.999.999", &tmp);
    printf("  inet_pton(\"999.999.999.999\") returned %d (0 = invalid format)\n", ret);

    ret = inet_pton(AF_INET, "not_an_ip", &tmp);
    printf("  inet_pton(\"not_an_ip\") returned %d (0 = invalid format)\n", ret);

    printf("\n");
}

/* ============================================================
 * Section 2: Legacy API - inet_addr / inet_ntoa
 *
 * inet_addr:
 *   - Converts IPv4 string to network byte order uint32_t
 *   - Returns INADDR_NONE (0xFFFFFFFF) on error
 *   - Problem: cannot distinguish "255.255.255.255" from error
 *
 * inet_ntoa:
 *   - Converts struct in_addr to string
 *   - DANGEROUS: returns pointer to static buffer (not thread-safe)
 *   - Subsequent calls overwrite previous result!
 * ============================================================ */
static void demo_inet_addr_ntoa(void)
{
    printf("=== Section 2: inet_addr / inet_ntoa (Legacy - DO NOT USE) ===\n\n");

    /* --- inet_addr --- */
    in_addr_t addr = inet_addr("10.0.0.1");
    printf("[inet_addr]\n");
    printf("  inet_addr(\"10.0.0.1\") = 0x%08X\n", addr);

    /* Show the ambiguity problem */
    in_addr_t bad = inet_addr("255.255.255.255");
    in_addr_t err = inet_addr("invalid");
    printf("  inet_addr(\"255.255.255.255\") = 0x%08X\n", bad);
    printf("  inet_addr(\"invalid\")         = 0x%08X\n", err);
    printf("  Problem: both return 0x%08X - cannot tell valid from error!\n\n", (uint32_t)INADDR_NONE);

    /* --- inet_ntoa danger demo --- */
    printf("[inet_ntoa - DANGEROUS static buffer]\n");
    struct in_addr a1, a2;
    a1.s_addr = inet_addr("192.168.1.1");
    a2.s_addr = inet_addr("10.0.0.1");

    char *s1 = inet_ntoa(a1);
    char *s2 = inet_ntoa(a2);  /* This overwrites the buffer used by s1! */

    printf("  After two inet_ntoa calls:\n");
    printf("  s1 = \"%s\" (expected \"192.168.1.1\")\n", s1);
    printf("  s2 = \"%s\" (expected \"10.0.0.1\")\n", s2);
    printf("  s1 and s2 point to the SAME static buffer!\n");
    printf("  s1 == s2 ? %s (both at %p)\n",
           (s1 == s2) ? "YES" : "NO", (void *)s1);
    printf("  -> Always use inet_ntop() instead!\n\n");
}

/* ============================================================
 * Section 3: Subnet operations
 * ============================================================ */

/*
 * Calculate network address from IP and prefix length.
 * All addresses in network byte order.
 */
static uint32_t calc_network_addr(uint32_t ip_net_order, int prefix_len)
{
    /* Create mask in host byte order, then convert */
    uint32_t mask_host;
    if (prefix_len == 0)
        mask_host = 0;
    else
        mask_host = 0xFFFFFFFFU << (32 - prefix_len);

    uint32_t mask_net = htonl(mask_host);
    return ip_net_order & mask_net;
}

/*
 * Calculate broadcast address from IP and prefix length.
 */
static uint32_t calc_broadcast_addr(uint32_t ip_net_order, int prefix_len)
{
    uint32_t mask_host;
    if (prefix_len == 0)
        mask_host = 0;
    else
        mask_host = 0xFFFFFFFFU << (32 - prefix_len);

    uint32_t mask_net = htonl(mask_host);
    uint32_t inv_mask_net = ~mask_net;
    return ip_net_order | inv_mask_net;
}

/*
 * Calculate the number of usable host addresses in a subnet.
 * For /31 and /32, special rules apply (RFC 3021).
 */
static uint32_t calc_host_count(int prefix_len)
{
    if (prefix_len >= 32) return 0;
    if (prefix_len == 31) return 2;  /* point-to-point link, RFC 3021 */

    uint32_t total = 1U << (32 - prefix_len);
    return total - 2;  /* subtract network and broadcast addresses */
}

/*
 * Check if an IP address belongs to a given subnet.
 */
static int ip_in_subnet(uint32_t ip_net_order, uint32_t subnet_net_order, int prefix_len)
{
    uint32_t ip_network = calc_network_addr(ip_net_order, prefix_len);
    uint32_t sub_network = calc_network_addr(subnet_net_order, prefix_len);
    return (ip_network == sub_network);
}

/* Helper: convert network-order address to string */
static const char *ip_to_str(uint32_t addr_net_order)
{
    static char bufs[4][INET_ADDRSTRLEN];
    static int idx = 0;
    idx = (idx + 1) % 4;
    struct in_addr a = { .s_addr = addr_net_order };
    inet_ntop(AF_INET, &a, bufs[idx], INET_ADDRSTRLEN);
    return bufs[idx];
}

static void demo_subnet_ops(void)
{
    printf("=== Section 3: Subnet Operations ===\n\n");

    struct {
        const char *ip;
        int prefix;
    } tests[] = {
        {"192.168.1.130", 25},
        {"10.0.0.1",       8},
        {"172.16.5.200",  20},
        {"192.168.100.50", 24},
    };
    int n = sizeof(tests) / sizeof(tests[0]);

    for (int i = 0; i < n; i++) {
        struct in_addr ip;
        inet_pton(AF_INET, tests[i].ip, &ip);

        uint32_t network   = calc_network_addr(ip.s_addr, tests[i].prefix);
        uint32_t broadcast = calc_broadcast_addr(ip.s_addr, tests[i].prefix);
        uint32_t hosts     = calc_host_count(tests[i].prefix);

        /* Calculate subnet mask for display */
        uint32_t mask_host = (tests[i].prefix == 0) ? 0 :
                             (0xFFFFFFFFU << (32 - tests[i].prefix));
        uint32_t mask_net = htonl(mask_host);

        printf("  IP: %s/%d\n", tests[i].ip, tests[i].prefix);
        printf("    Subnet Mask:       %s\n", ip_to_str(mask_net));
        printf("    Network Address:   %s\n", ip_to_str(network));
        printf("    Broadcast Address: %s\n", ip_to_str(broadcast));
        printf("    Usable Hosts:      %u\n", hosts);

        /* First and last usable host */
        if (hosts > 0 && tests[i].prefix < 31) {
            uint32_t first_host = htonl(ntohl(network) + 1);
            uint32_t last_host  = htonl(ntohl(broadcast) - 1);
            printf("    Host Range:        %s - %s\n",
                   ip_to_str(first_host), ip_to_str(last_host));
        }
        printf("\n");
    }

    /* --- Subnet membership test --- */
    printf("[Subnet membership check]\n");

    struct {
        const char *ip;
        const char *subnet;
        int prefix;
        int expected;
    } membership_tests[] = {
        {"192.168.1.100", "192.168.1.0",   24, 1},
        {"192.168.2.100", "192.168.1.0",   24, 0},
        {"10.1.2.3",      "10.0.0.0",       8, 1},
        {"172.16.15.255", "172.16.0.0",    12, 1},
        {"172.32.0.1",    "172.16.0.0",    12, 0},
        {"192.168.1.200", "192.168.1.128", 25, 1},
        {"192.168.1.100", "192.168.1.128", 25, 0},
    };
    int nm = sizeof(membership_tests) / sizeof(membership_tests[0]);

    for (int i = 0; i < nm; i++) {
        struct in_addr ip, subnet;
        inet_pton(AF_INET, membership_tests[i].ip, &ip);
        inet_pton(AF_INET, membership_tests[i].subnet, &subnet);

        int result = ip_in_subnet(ip.s_addr, subnet.s_addr, membership_tests[i].prefix);
        int pass = (result == membership_tests[i].expected);

        printf("  %s in %s/%d ? %s (expected %s) [%s]\n",
               membership_tests[i].ip,
               membership_tests[i].subnet,
               membership_tests[i].prefix,
               result ? "YES" : "NO",
               membership_tests[i].expected ? "YES" : "NO",
               pass ? "PASS" : "FAIL");
    }
    printf("\n");
}

int main(void)
{
    printf("========================================\n");
    printf("  IP Address Operations Demo\n");
    printf("========================================\n\n");

    demo_inet_pton_ntop();
    demo_inet_addr_ntoa();
    demo_subnet_ops();

    return 0;
}
