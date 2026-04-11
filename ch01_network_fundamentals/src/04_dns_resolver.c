/*
 * 04_dns_resolver.c - DNS resolution using legacy and modern APIs
 *
 * Compile: gcc -Wall -Wextra -g -o bin/04_dns_resolver src/04_dns_resolver.c
 *
 * Demonstrates:
 *   - gethostbyname() (legacy, NOT thread-safe, IPv4 only)
 *   - getaddrinfo()   (modern, thread-safe, supports IPv4/IPv6)
 *   - freeaddrinfo()  for proper resource cleanup
 *   - Differences between the two APIs
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <sys/types.h>
#include <sys/socket.h>

/* ============================================================
 * Method 1: gethostbyname (Legacy API)
 *
 * Limitations:
 *   - Only supports IPv4 (AF_INET)
 *   - Returns pointer to static data (NOT thread-safe)
 *   - Uses h_errno for error reporting (non-standard)
 *   - Deprecated by POSIX
 * ============================================================ */
static void demo_gethostbyname(const char *hostname)
{
    printf("=== gethostbyname (Legacy API) ===\n");
    printf("Resolving: %s\n\n", hostname);

    struct hostent *he = gethostbyname(hostname);
    if (he == NULL) {
        printf("  ERROR: gethostbyname failed: %s\n\n", hstrerror(h_errno));
        return;
    }

    printf("  Official name: %s\n", he->h_name);

    /* Print aliases */
    if (he->h_aliases[0]) {
        printf("  Aliases:\n");
        for (int i = 0; he->h_aliases[i] != NULL; i++) {
            printf("    %s\n", he->h_aliases[i]);
        }
    } else {
        printf("  Aliases: (none)\n");
    }

    printf("  Address type: %s\n",
           (he->h_addrtype == AF_INET) ? "IPv4" : "other");
    printf("  Address length: %d bytes\n", he->h_length);

    /* Print all resolved addresses */
    printf("  Addresses:\n");
    char buf[INET_ADDRSTRLEN];
    for (int i = 0; he->h_addr_list[i] != NULL; i++) {
        inet_ntop(AF_INET, he->h_addr_list[i], buf, sizeof(buf));
        printf("    [%d] %s\n", i, buf);
    }

    printf("\n  WARNING: gethostbyname() uses a static buffer.\n");
    printf("  Two calls in a row will overwrite the first result.\n");
    printf("  It is NOT thread-safe. Use getaddrinfo() instead.\n\n");
}

/* ============================================================
 * Method 2: getaddrinfo (Modern API)
 *
 * Advantages:
 *   - Supports both IPv4 and IPv6
 *   - Thread-safe (results are dynamically allocated)
 *   - Can resolve both hostname and service name
 *   - Protocol-independent
 *   - Uses standard gai_strerror for error messages
 *
 * IMPORTANT: Must call freeaddrinfo() to release memory!
 * ============================================================ */
static void demo_getaddrinfo(const char *hostname, const char *service)
{
    printf("=== getaddrinfo (Modern API) ===\n");
    printf("Resolving: host=\"%s\", service=\"%s\"\n\n", hostname,
           service ? service : "(null)");

    struct addrinfo hints, *res, *p;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_UNSPEC;    /* Accept both IPv4 and IPv6 */
    hints.ai_socktype = SOCK_STREAM;  /* TCP (use SOCK_DGRAM for UDP) */
    /* hints.ai_flags = AI_CANONNAME; */  /* Uncomment to get canonical name */

    int err = getaddrinfo(hostname, service, &hints, &res);
    if (err != 0) {
        printf("  ERROR: getaddrinfo failed: %s\n\n", gai_strerror(err));
        return;
    }

    /* Iterate through the linked list of results */
    int count = 0;
    for (p = res; p != NULL; p = p->ai_next) {
        char addr_buf[INET6_ADDRSTRLEN];
        void *addr_ptr;
        const char *family_str;
        int port = 0;

        if (p->ai_family == AF_INET) {
            /* IPv4 */
            struct sockaddr_in *ipv4 = (struct sockaddr_in *)p->ai_addr;
            addr_ptr = &(ipv4->sin_addr);
            port = ntohs(ipv4->sin_port);
            family_str = "IPv4";
        } else if (p->ai_family == AF_INET6) {
            /* IPv6 */
            struct sockaddr_in6 *ipv6 = (struct sockaddr_in6 *)p->ai_addr;
            addr_ptr = &(ipv6->sin6_addr);
            port = ntohs(ipv6->sin6_port);
            family_str = "IPv6";
        } else {
            printf("  [%d] Unknown address family: %d\n", count, p->ai_family);
            count++;
            continue;
        }

        inet_ntop(p->ai_family, addr_ptr, addr_buf, sizeof(addr_buf));

        const char *socktype_str = "unknown";
        if (p->ai_socktype == SOCK_STREAM) socktype_str = "STREAM(TCP)";
        else if (p->ai_socktype == SOCK_DGRAM) socktype_str = "DGRAM(UDP)";
        else if (p->ai_socktype == SOCK_RAW) socktype_str = "RAW";

        printf("  [%d] %s  %-40s  port=%d  type=%s\n",
               count, family_str, addr_buf, port, socktype_str);
        count++;
    }

    printf("\n  Total results: %d\n", count);

    /*
     * CRITICAL: Always free the result linked list!
     * Forgetting this causes memory leaks.
     */
    freeaddrinfo(res);
    printf("  freeaddrinfo() called - resources released.\n\n");
}

/* ============================================================
 * Compare the two APIs side by side
 * ============================================================ */
static void show_api_comparison(void)
{
    printf("=== API Comparison ===\n\n");
    printf("  %-25s %-25s %-25s\n", "Feature", "gethostbyname", "getaddrinfo");
    printf("  %-25s %-25s %-25s\n", "-------------------------",
           "-------------------------", "-------------------------");
    printf("  %-25s %-25s %-25s\n", "IPv6 support",      "NO",  "YES");
    printf("  %-25s %-25s %-25s\n", "Thread-safe",       "NO",  "YES");
    printf("  %-25s %-25s %-25s\n", "Service resolution", "NO",  "YES");
    printf("  %-25s %-25s %-25s\n", "Protocol hints",    "NO",  "YES");
    printf("  %-25s %-25s %-25s\n", "Error reporting",   "h_errno", "gai_strerror");
    printf("  %-25s %-25s %-25s\n", "Memory management", "Static buffer", "Dynamic (freeaddrinfo)");
    printf("  %-25s %-25s %-25s\n", "POSIX status",      "Deprecated", "Current standard");
    printf("\n  Recommendation: ALWAYS use getaddrinfo() in new code.\n\n");
}

int main(int argc, char *argv[])
{
    const char *hostname = "localhost";

    if (argc > 1)
        hostname = argv[1];

    printf("========================================\n");
    printf("  DNS Resolver Demo\n");
    printf("========================================\n\n");

    printf("Usage: %s [hostname]\n", argv[0]);
    printf("Default hostname: %s\n\n", hostname);

    /* Demo legacy API */
    demo_gethostbyname(hostname);

    /* Demo modern API - resolve hostname with HTTP service */
    demo_getaddrinfo(hostname, "80");

    /* Demo modern API - resolve with NULL service */
    demo_getaddrinfo(hostname, NULL);

    /* Try a well-known hostname to show multiple results */
    if (strcmp(hostname, "localhost") == 0) {
        printf("--- Trying additional hostnames for variety ---\n\n");
        demo_getaddrinfo("localhost", "http");
    }

    /* Show comparison */
    show_api_comparison();

    return 0;
}
