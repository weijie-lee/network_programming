/*
 * 02_address_convert.c - Demonstrate sockaddr_in, inet_pton/ntop, byte order
 *
 * Compile: gcc -Wall -Wextra -g -o 02_address_convert 02_address_convert.c
 * Run:     ./02_address_convert
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <netinet/in.h>

/* Print raw bytes of a memory region in hex */
static void hexdump(const char *label, const void *data, size_t len)
{
    const unsigned char *p = data;
    printf("  %s (%zu bytes): ", label, len);
    for (size_t i = 0; i < len; i++)
        printf("%02x ", p[i]);
    printf("\n");
}

int main(void)
{
    /* -------------------------------------------------------
     * 1. Fill a sockaddr_in structure manually
     * ------------------------------------------------------- */
    printf("=== Filling sockaddr_in structure ===\n\n");

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));

    addr.sin_family = AF_INET;
    addr.sin_port   = htons(8080);

    /* Convert string IP to binary using inet_pton */
    int ret = inet_pton(AF_INET, "192.168.1.100", &addr.sin_addr);
    if (ret != 1) {
        fprintf(stderr, "inet_pton failed (ret=%d)\n", ret);
        exit(EXIT_FAILURE);
    }

    printf("Structure fields:\n");
    printf("  sin_family = %d (AF_INET = %d)\n", addr.sin_family, AF_INET);
    printf("  sin_port   = %u (network order) = %u (host order)\n",
           (unsigned)addr.sin_port, (unsigned)ntohs(addr.sin_port));
    printf("  sin_addr   = 0x%08x (network order)\n",
           addr.sin_addr.s_addr);

    printf("\nStructure sizes:\n");
    printf("  sizeof(struct sockaddr)    = %zu\n", sizeof(struct sockaddr));
    printf("  sizeof(struct sockaddr_in) = %zu\n", sizeof(struct sockaddr_in));
    printf("  sizeof(struct in_addr)     = %zu\n", sizeof(struct in_addr));

    /* -------------------------------------------------------
     * 2. Show byte order of port in memory
     * ------------------------------------------------------- */
    printf("\n=== Byte order in memory ===\n\n");

    uint16_t port_host = 8080;
    uint16_t port_net  = htons(8080);

    printf("Port 8080 (0x1F90):\n");
    hexdump("host order ", &port_host, sizeof(port_host));
    hexdump("network order", &port_net, sizeof(port_net));
    printf("  On x86 (little-endian): host stores LSB first\n");
    printf("  Network (big-endian):   MSB first (0x1f 0x90)\n");

    /* Show byte order of IP address in memory */
    printf("\nIP 192.168.1.100:\n");
    hexdump("in sin_addr  ", &addr.sin_addr, sizeof(addr.sin_addr));
    printf("  Bytes: 192=0xc0, 168=0xa8, 1=0x01, 100=0x64\n");
    printf("  Network byte order stores in natural reading order\n");

    /* -------------------------------------------------------
     * 3. inet_pton and inet_ntop conversions
     * ------------------------------------------------------- */
    printf("\n=== inet_pton / inet_ntop conversions ===\n\n");

    const char *test_ips[] = {
        "10.0.0.1",
        "127.0.0.1",
        "255.255.255.255",
        "0.0.0.0",
        NULL
    };

    for (int i = 0; test_ips[i] != NULL; i++) {
        struct in_addr tmp;
        char buf[INET_ADDRSTRLEN];

        ret = inet_pton(AF_INET, test_ips[i], &tmp);
        if (ret != 1) {
            printf("  inet_pton(\"%s\") failed\n", test_ips[i]);
            continue;
        }

        inet_ntop(AF_INET, &tmp, buf, sizeof(buf));
        printf("  \"%s\" -> 0x%08x -> \"%s\"\n",
               test_ips[i], ntohl(tmp.s_addr), buf);
    }

    /* Test invalid addresses */
    printf("\nInvalid address tests:\n");
    struct in_addr dummy;
    const char *bad_ips[] = {
        "256.1.1.1",
        "abc.def",
        "",
        NULL
    };
    for (int i = 0; bad_ips[i] != NULL; i++) {
        ret = inet_pton(AF_INET, bad_ips[i], &dummy);
        printf("  inet_pton(\"%s\") = %d %s\n",
               bad_ips[i], ret,
               ret == 0 ? "(not a valid address)" : "(error)");
    }

    /* -------------------------------------------------------
     * 4. IPv6 address conversion
     * ------------------------------------------------------- */
    printf("\n=== IPv6 address conversion ===\n\n");

    struct in6_addr addr6;
    char buf6[INET6_ADDRSTRLEN];

    ret = inet_pton(AF_INET6, "::1", &addr6);
    if (ret == 1) {
        inet_ntop(AF_INET6, &addr6, buf6, sizeof(buf6));
        printf("  \"::1\" -> \"%s\"\n", buf6);
        hexdump("in6_addr bytes", &addr6, sizeof(addr6));
    }

    ret = inet_pton(AF_INET6, "fe80::1", &addr6);
    if (ret == 1) {
        inet_ntop(AF_INET6, &addr6, buf6, sizeof(buf6));
        printf("  \"fe80::1\" -> \"%s\"\n", buf6);
        hexdump("in6_addr bytes", &addr6, sizeof(addr6));
    }

    /* -------------------------------------------------------
     * 5. Demonstrate htons/htonl with various values
     * ------------------------------------------------------- */
    printf("\n=== htons / htonl demonstrations ===\n\n");

    uint16_t ports[] = {80, 443, 8080, 0, 65535};
    printf("Port conversions (htons):\n");
    for (int i = 0; i < 5; i++) {
        uint16_t net = htons(ports[i]);
        printf("  port %5u: host=0x%04x  net=0x%04x\n",
               ports[i], ports[i], net);
    }

    printf("\nSpecial address constants (htonl):\n");
    printf("  INADDR_ANY       = 0x%08x -> htonl = 0x%08x\n",
           INADDR_ANY, htonl(INADDR_ANY));
    printf("  INADDR_LOOPBACK  = 0x%08x -> htonl = 0x%08x\n",
           INADDR_LOOPBACK, htonl(INADDR_LOOPBACK));
    printf("  INADDR_BROADCAST = 0x%08x -> htonl = 0x%08x\n",
           INADDR_BROADCAST, htonl(INADDR_BROADCAST));

    /* -------------------------------------------------------
     * 6. The cast between sockaddr and sockaddr_in
     * ------------------------------------------------------- */
    printf("\n=== Casting between sockaddr types ===\n\n");

    struct sockaddr_in my_addr;
    memset(&my_addr, 0, sizeof(my_addr));
    my_addr.sin_family = AF_INET;
    my_addr.sin_port = htons(9999);
    inet_pton(AF_INET, "10.20.30.40", &my_addr.sin_addr);

    /* Cast to generic sockaddr - this is what bind/connect expect */
    struct sockaddr *generic = (struct sockaddr *)&my_addr;

    printf("  sockaddr_in: family=%d, port=%d, addr=%s\n",
           my_addr.sin_family,
           ntohs(my_addr.sin_port),
           "10.20.30.40");

    printf("  sockaddr:    sa_family=%d (same value, same offset)\n",
           generic->sa_family);

    printf("  The cast works because sa_family is at the same offset\n");
    printf("  in both structures, and the kernel uses it to determine\n");
    printf("  the actual address type.\n");

    hexdump("sockaddr_in raw", &my_addr, sizeof(my_addr));
    hexdump("sockaddr    raw", generic, sizeof(struct sockaddr));

    printf("\nDone.\n");
    return 0;
}
