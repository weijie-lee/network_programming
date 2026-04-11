/*
 * 07_getaddrinfo_demo.c - Modern DNS and address resolution using getaddrinfo()
 *
 * Demonstrates:
 * 1. getaddrinfo() for DNS resolution (IPv4 and IPv6)
 * 2. Iterating through returned address list
 * 3. Using results to connect to a server
 * 4. Comparison with legacy gethostbyname()
 * 5. Server-side usage with AI_PASSIVE
 *
 * Usage: ./07_getaddrinfo_demo [hostname] [service]
 *        Default: hostname=localhost, service=80
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>

/* Convert address family to string */
static const char *family_str(int family)
{
    switch (family) {
    case AF_INET:   return "IPv4";
    case AF_INET6:  return "IPv6";
    case AF_UNSPEC: return "Unspecified";
    default:        return "Unknown";
    }
}

/* Convert socket type to string */
static const char *socktype_str(int type)
{
    switch (type) {
    case SOCK_STREAM: return "STREAM (TCP)";
    case SOCK_DGRAM:  return "DGRAM (UDP)";
    case SOCK_RAW:    return "RAW";
    default:          return "Unknown";
    }
}

/* Convert protocol to string */
static const char *protocol_str(int proto)
{
    switch (proto) {
    case IPPROTO_TCP: return "TCP";
    case IPPROTO_UDP: return "UDP";
    case 0:           return "Any";
    default:          return "Unknown";
    }
}

/* Convert sockaddr to a readable string */
static void addr_to_string(const struct sockaddr *sa, socklen_t salen,
                            char *host, size_t hostlen,
                            char *port, size_t portlen)
{
    int ret = getnameinfo(sa, salen,
                          host, (socklen_t)hostlen,
                          port, (socklen_t)portlen,
                          NI_NUMERICHOST | NI_NUMERICSERV);
    if (ret != 0) {
        snprintf(host, hostlen, "(error: %s)", gai_strerror(ret));
        snprintf(port, portlen, "?");
    }
}

/*
 * Demonstrate 1: getaddrinfo() for DNS resolution
 * Shows all addresses returned for a hostname
 */
static void demo_resolve(const char *hostname, const char *service)
{
    printf("\n========== getaddrinfo() Resolution ==========\n");
    printf("Resolving: host=\"%s\", service=\"%s\"\n\n",
           hostname ? hostname : "(null)",
           service ? service : "(null)");

    struct addrinfo hints, *res, *p;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;      /* Return both IPv4 and IPv6 */
    hints.ai_socktype = SOCK_STREAM;  /* TCP */
    hints.ai_flags = AI_CANONNAME;    /* Request canonical name */

    int ret = getaddrinfo(hostname, service, &hints, &res);
    if (ret != 0) {
        fprintf(stderr, "getaddrinfo error: %s (code %d)\n",
                gai_strerror(ret), ret);
        return;
    }

    /* Iterate through all returned addresses */
    int count = 0;
    for (p = res; p != NULL; p = p->ai_next) {
        count++;
        char host_str[NI_MAXHOST];
        char port_str[NI_MAXSERV];
        addr_to_string(p->ai_addr, p->ai_addrlen,
                       host_str, sizeof(host_str),
                       port_str, sizeof(port_str));

        printf("  Result #%d:\n", count);
        printf("    Family:    %s (ai_family=%d)\n",
               family_str(p->ai_family), p->ai_family);
        printf("    SockType:  %s (ai_socktype=%d)\n",
               socktype_str(p->ai_socktype), p->ai_socktype);
        printf("    Protocol:  %s (ai_protocol=%d)\n",
               protocol_str(p->ai_protocol), p->ai_protocol);
        printf("    Address:   %s:%s\n", host_str, port_str);
        printf("    AddrLen:   %u bytes\n", (unsigned)p->ai_addrlen);
        if (p->ai_canonname)
            printf("    Canonical: %s\n", p->ai_canonname);
        printf("\n");
    }
    printf("Total results: %d\n", count);

    freeaddrinfo(res);
}

/*
 * Demonstrate 2: Using getaddrinfo() results to connect
 * Tries each address until one succeeds (standard pattern)
 */
static void demo_connect(const char *hostname, const char *service)
{
    printf("\n========== Connect Using getaddrinfo() ==========\n");
    printf("Attempting to connect to %s:%s ...\n\n", hostname, service);

    struct addrinfo hints, *res, *p;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    int ret = getaddrinfo(hostname, service, &hints, &res);
    if (ret != 0) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(ret));
        return;
    }

    int sockfd = -1;
    int attempt = 0;

    for (p = res; p != NULL; p = p->ai_next) {
        attempt++;
        char host_str[NI_MAXHOST], port_str[NI_MAXSERV];
        addr_to_string(p->ai_addr, p->ai_addrlen,
                       host_str, sizeof(host_str),
                       port_str, sizeof(port_str));

        printf("  Attempt #%d: %s [%s]:%s ... ",
               attempt, family_str(p->ai_family), host_str, port_str);
        fflush(stdout);

        sockfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (sockfd < 0) {
            printf("socket() failed: %s\n", strerror(errno));
            continue;
        }

        /* Set a short connect timeout */
        struct timeval tv = {2, 0};
        setsockopt(sockfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        if (connect(sockfd, p->ai_addr, p->ai_addrlen) == 0) {
            printf("CONNECTED!\n");

            /* Show local and remote addresses */
            struct sockaddr_storage local;
            socklen_t local_len = sizeof(local);
            if (getsockname(sockfd, (struct sockaddr *)&local, &local_len) == 0) {
                char lhost[NI_MAXHOST], lport[NI_MAXSERV];
                addr_to_string((struct sockaddr *)&local, local_len,
                               lhost, sizeof(lhost), lport, sizeof(lport));
                printf("    Local address:  [%s]:%s\n", lhost, lport);
            }

            struct sockaddr_storage peer;
            socklen_t peer_len = sizeof(peer);
            if (getpeername(sockfd, (struct sockaddr *)&peer, &peer_len) == 0) {
                char phost[NI_MAXHOST], pport[NI_MAXSERV];
                addr_to_string((struct sockaddr *)&peer, peer_len,
                               phost, sizeof(phost), pport, sizeof(pport));
                printf("    Remote address: [%s]:%s\n", phost, pport);
            }

            close(sockfd);
            sockfd = -1;
            break;
        }

        printf("failed: %s\n", strerror(errno));
        close(sockfd);
        sockfd = -1;
    }

    if (p == NULL) {
        printf("  All connection attempts failed.\n");
    }

    freeaddrinfo(res);
}

/*
 * Demonstrate 3: AI_PASSIVE for server binding
 */
static void demo_server_bind(const char *service)
{
    printf("\n========== AI_PASSIVE for Server Binding ==========\n");
    printf("Resolving for server bind on port %s ...\n\n", service);

    struct addrinfo hints, *res, *p;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;  /* Wildcard address for bind */

    int ret = getaddrinfo(NULL, service, &hints, &res);
    if (ret != 0) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(ret));
        return;
    }

    int count = 0;
    for (p = res; p != NULL; p = p->ai_next) {
        count++;
        char host_str[NI_MAXHOST], port_str[NI_MAXSERV];
        addr_to_string(p->ai_addr, p->ai_addrlen,
                       host_str, sizeof(host_str),
                       port_str, sizeof(port_str));

        printf("  Bind option #%d: %s [%s]:%s\n",
               count, family_str(p->ai_family), host_str, port_str);

        /* Actually try binding */
        int fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) {
            printf("    socket() failed: %s\n", strerror(errno));
            continue;
        }

        int opt = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

        /* For IPv6, set IPV6_V6ONLY to avoid conflict with IPv4 */
        if (p->ai_family == AF_INET6) {
            setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &opt, sizeof(opt));
        }

        if (bind(fd, p->ai_addr, p->ai_addrlen) == 0) {
            printf("    bind() succeeded\n");
        } else {
            printf("    bind() failed: %s\n", strerror(errno));
        }

        close(fd);
    }

    freeaddrinfo(res);
}

/*
 * Demonstrate 4: Comparison with legacy gethostbyname()
 * Shows why getaddrinfo is preferred
 */
static void demo_legacy_comparison(const char *hostname)
{
    printf("\n========== Legacy gethostbyname() Comparison ==========\n");
    printf("Resolving \"%s\" with gethostbyname (deprecated)...\n\n", hostname);

    /* Legacy approach - IPv4 only, not thread-safe */
    struct hostent *he = gethostbyname(hostname);
    if (!he) {
        printf("  gethostbyname failed: %s\n", hstrerror(h_errno));
    } else {
        printf("  Official name: %s\n", he->h_name);
        printf("  Address type:  %s (h_addrtype=%d)\n",
               he->h_addrtype == AF_INET ? "IPv4" : "Other", he->h_addrtype);

        for (int i = 0; he->h_addr_list[i] != NULL; i++) {
            char addr_str[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, he->h_addr_list[i], addr_str, sizeof(addr_str));
            printf("  Address #%d: %s\n", i + 1, addr_str);
        }

        for (int i = 0; he->h_aliases[i] != NULL; i++) {
            printf("  Alias: %s\n", he->h_aliases[i]);
        }
    }

    printf("\n  Limitations of gethostbyname():\n");
    printf("    - IPv4 only (no IPv6 support)\n");
    printf("    - Not thread-safe (uses static buffer)\n");
    printf("    - No service/port resolution\n");
    printf("    - No socket type hints\n");
    printf("    - Deprecated by POSIX\n");
    printf("\n  Advantages of getaddrinfo():\n");
    printf("    - Supports IPv4 and IPv6\n");
    printf("    - Thread-safe (returns allocated result)\n");
    printf("    - Resolves service names (e.g., \"http\" -> 80)\n");
    printf("    - Returns ready-to-use sockaddr structures\n");
    printf("    - Protocol-independent programming\n");
}

/*
 * Demonstrate 5: Numeric address resolution (AI_NUMERICHOST)
 */
static void demo_numeric(void)
{
    printf("\n========== Numeric Address Resolution ==========\n");

    struct addrinfo hints, *res;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;

    /* Test with numeric IPv4 address */
    printf("Resolving numeric \"192.168.1.1:8080\" ...\n");
    int ret = getaddrinfo("192.168.1.1", "8080", &hints, &res);
    if (ret == 0) {
        char host_str[NI_MAXHOST], port_str[NI_MAXSERV];
        addr_to_string(res->ai_addr, res->ai_addrlen,
                       host_str, sizeof(host_str),
                       port_str, sizeof(port_str));
        printf("  Result: %s [%s]:%s\n",
               family_str(res->ai_family), host_str, port_str);
        freeaddrinfo(res);
    } else {
        printf("  Error: %s\n", gai_strerror(ret));
    }

    /* Test with numeric IPv6 address */
    printf("Resolving numeric \"::1:22\" ...\n");
    ret = getaddrinfo("::1", "22", &hints, &res);
    if (ret == 0) {
        char host_str[NI_MAXHOST], port_str[NI_MAXSERV];
        addr_to_string(res->ai_addr, res->ai_addrlen,
                       host_str, sizeof(host_str),
                       port_str, sizeof(port_str));
        printf("  Result: %s [%s]:%s\n",
               family_str(res->ai_family), host_str, port_str);
        freeaddrinfo(res);
    } else {
        printf("  Error: %s\n", gai_strerror(ret));
    }

    /* Test with hostname (should fail with AI_NUMERICHOST) */
    printf("Resolving \"localhost\" with AI_NUMERICHOST (should fail) ...\n");
    ret = getaddrinfo("localhost", "80", &hints, &res);
    if (ret == 0) {
        printf("  Unexpected success\n");
        freeaddrinfo(res);
    } else {
        printf("  Expected error: %s\n", gai_strerror(ret));
    }
}

int main(int argc, char *argv[])
{
    const char *hostname = "localhost";
    const char *service = "80";

    if (argc > 1) hostname = argv[1];
    if (argc > 2) service = argv[2];

    printf("=== getaddrinfo() Demo ===\n");
    printf("Modern, protocol-independent address resolution\n");

    /* Demo 1: Basic resolution */
    demo_resolve(hostname, service);

    /* Demo 2: Connect using getaddrinfo results */
    demo_connect(hostname, service);

    /* Demo 3: Server-side binding with AI_PASSIVE */
    demo_server_bind("19500");

    /* Demo 4: Legacy comparison */
    demo_legacy_comparison(hostname);

    /* Demo 5: Numeric address resolution */
    demo_numeric();

    printf("\n=== Demo Complete ===\n");
    return 0;
}
