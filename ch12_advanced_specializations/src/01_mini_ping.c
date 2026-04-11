/*
 * 01_mini_ping.c - A minimal ping implementation using raw sockets
 *
 * Sends ICMP Echo Request packets and receives Echo Reply packets.
 * Calculates RTT and displays statistics similar to the real ping command.
 *
 * NOTE: Requires root privileges or CAP_NET_RAW capability.
 *   sudo ./mini_ping <destination_ip>
 *   -- or --
 *   sudo setcap cap_net_raw=eip ./mini_ping
 *
 * Usage: ./mini_ping [-c count] <destination_ip>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
#include <float.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <netinet/ip_icmp.h>
#include <arpa/inet.h>

#define PING_PKT_SIZE    64
#define PING_TIMEOUT_SEC 1
#define DEFAULT_COUNT    4
#define PING_INTERVAL_US 1000000  /* 1 second between pings */

/* Global state for signal handler */
static volatile int g_running = 1;
static int g_packets_sent = 0;
static int g_packets_received = 0;
static double g_rtt_min = DBL_MAX;
static double g_rtt_max = 0.0;
static double g_rtt_sum = 0.0;
static char g_dest_ip[INET_ADDRSTRLEN];

/* ------------------------------------------------------------------ */
/* ICMP checksum (RFC 1071)                                           */
/* ------------------------------------------------------------------ */
static uint16_t icmp_checksum(void *data, int len)
{
    uint16_t *buf = (uint16_t *)data;
    uint32_t sum = 0;

    while (len > 1) {
        sum += *buf++;
        len -= 2;
    }
    if (len == 1)
        sum += *(uint8_t *)buf;

    /* Fold 32-bit sum into 16 bits */
    sum = (sum >> 16) + (sum & 0xFFFF);
    sum += (sum >> 16);

    return (uint16_t)(~sum);
}

/* ------------------------------------------------------------------ */
/* Get current time in milliseconds (monotonic clock)                 */
/* ------------------------------------------------------------------ */
static double get_time_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1.0e6;
}

/* ------------------------------------------------------------------ */
/* Print final statistics                                             */
/* ------------------------------------------------------------------ */
static void print_stats(void)
{
    printf("\n--- %s ping statistics ---\n", g_dest_ip);
    printf("%d packets transmitted, %d received, %.0f%% packet loss\n",
           g_packets_sent, g_packets_received,
           g_packets_sent > 0
               ? 100.0 * (g_packets_sent - g_packets_received) / g_packets_sent
               : 0.0);

    if (g_packets_received > 0) {
        printf("rtt min/avg/max = %.3f/%.3f/%.3f ms\n",
               g_rtt_min,
               g_rtt_sum / g_packets_received,
               g_rtt_max);
    }
}

/* ------------------------------------------------------------------ */
/* SIGINT handler - print stats and exit                              */
/* ------------------------------------------------------------------ */
static void sigint_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

/* ------------------------------------------------------------------ */
/* Build ICMP Echo Request packet                                     */
/* ------------------------------------------------------------------ */
static void build_icmp_packet(uint8_t *pkt, int pkt_size,
                              uint16_t id, uint16_t seq)
{
    struct icmphdr *icmp = (struct icmphdr *)pkt;

    memset(pkt, 0, pkt_size);

    icmp->type             = ICMP_ECHO;       /* Type 8 */
    icmp->code             = 0;
    icmp->un.echo.id       = htons(id);
    icmp->un.echo.sequence = htons(seq);

    /* Fill payload with timestamp */
    double now = get_time_ms();
    if (pkt_size > (int)(sizeof(struct icmphdr) + sizeof(double))) {
        memcpy(pkt + sizeof(struct icmphdr), &now, sizeof(double));
    }

    /* Fill remaining payload with pattern */
    for (int i = sizeof(struct icmphdr) + sizeof(double); i < pkt_size; i++) {
        pkt[i] = (uint8_t)(i & 0xFF);
    }

    /* Checksum must be computed last (with checksum field set to 0) */
    icmp->checksum = 0;
    icmp->checksum = icmp_checksum(pkt, pkt_size);
}

/* ------------------------------------------------------------------ */
/* Send one ping and receive the reply                                */
/* ------------------------------------------------------------------ */
static int send_ping(int sockfd, struct sockaddr_in *dest,
                     uint16_t id, uint16_t seq)
{
    uint8_t send_buf[PING_PKT_SIZE];
    uint8_t recv_buf[1024];

    /* Build and send ICMP Echo Request */
    build_icmp_packet(send_buf, PING_PKT_SIZE, id, seq);

    double send_time = get_time_ms();

    ssize_t sent = sendto(sockfd, send_buf, PING_PKT_SIZE, 0,
                          (struct sockaddr *)dest, sizeof(*dest));
    if (sent < 0) {
        perror("sendto");
        return -1;
    }
    g_packets_sent++;

    /* Receive reply */
    struct sockaddr_in from;
    socklen_t fromlen = sizeof(from);

    ssize_t received = recvfrom(sockfd, recv_buf, sizeof(recv_buf), 0,
                                (struct sockaddr *)&from, &fromlen);
    if (received < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            printf("Request timeout for icmp_seq %d\n", seq);
            return -1;
        }
        perror("recvfrom");
        return -1;
    }

    double recv_time = get_time_ms();

    /* Parse IP header to find ICMP payload */
    struct iphdr *ip = (struct iphdr *)recv_buf;
    int ip_hdr_len = ip->ihl * 4;

    if (received < ip_hdr_len + (ssize_t)sizeof(struct icmphdr)) {
        fprintf(stderr, "Received packet too short\n");
        return -1;
    }

    struct icmphdr *icmp = (struct icmphdr *)(recv_buf + ip_hdr_len);

    /* Verify it's an Echo Reply for our ID */
    if (icmp->type != ICMP_ECHOREPLY) {
        fprintf(stderr, "Received ICMP type %d (expected Echo Reply)\n",
                icmp->type);
        return -1;
    }

    if (ntohs(icmp->un.echo.id) != id) {
        /* Not our packet, ignore */
        return -1;
    }

    /* Calculate RTT */
    double rtt = recv_time - send_time;

    /* Update statistics */
    g_packets_received++;
    g_rtt_sum += rtt;
    if (rtt < g_rtt_min) g_rtt_min = rtt;
    if (rtt > g_rtt_max) g_rtt_max = rtt;

    /* Display result */
    char from_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &from.sin_addr, from_ip, sizeof(from_ip));

    printf("%zd bytes from %s: icmp_seq=%d ttl=%d time=%.3f ms\n",
           received - ip_hdr_len,
           from_ip,
           ntohs(icmp->un.echo.sequence),
           ip->ttl,
           rtt);

    return 0;
}

/* ------------------------------------------------------------------ */
/* Usage                                                              */
/* ------------------------------------------------------------------ */
static void usage(const char *prog)
{
    fprintf(stderr, "Usage: %s [-c count] <destination_ip>\n", prog);
    fprintf(stderr, "  -c count   Number of pings to send (default: %d)\n",
            DEFAULT_COUNT);
    fprintf(stderr, "\nRequires root or CAP_NET_RAW capability.\n");
    exit(EXIT_FAILURE);
}

/* ------------------------------------------------------------------ */
/* Main                                                               */
/* ------------------------------------------------------------------ */
int main(int argc, char *argv[])
{
    int count = DEFAULT_COUNT;
    int opt;

    while ((opt = getopt(argc, argv, "c:h")) != -1) {
        switch (opt) {
        case 'c':
            count = atoi(optarg);
            if (count <= 0) {
                fprintf(stderr, "Invalid count: %s\n", optarg);
                exit(EXIT_FAILURE);
            }
            break;
        case 'h':
        default:
            usage(argv[0]);
        }
    }

    if (optind >= argc) {
        usage(argv[0]);
    }

    const char *dest_str = argv[optind];
    strncpy(g_dest_ip, dest_str, sizeof(g_dest_ip) - 1);
    g_dest_ip[sizeof(g_dest_ip) - 1] = '\0';

    /* Resolve destination address */
    struct sockaddr_in dest;
    memset(&dest, 0, sizeof(dest));
    dest.sin_family = AF_INET;
    if (inet_pton(AF_INET, dest_str, &dest.sin_addr) != 1) {
        fprintf(stderr, "Invalid address: %s\n", dest_str);
        exit(EXIT_FAILURE);
    }

    /* Create raw ICMP socket */
    int sockfd = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (sockfd < 0) {
        perror("socket (SOCK_RAW, IPPROTO_ICMP) - are you root?");
        exit(EXIT_FAILURE);
    }

    /* Set receive timeout */
    struct timeval tv;
    tv.tv_sec = PING_TIMEOUT_SEC;
    tv.tv_usec = 0;
    if (setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0) {
        perror("setsockopt SO_RCVTIMEO");
        close(sockfd);
        exit(EXIT_FAILURE);
    }

    /* Install SIGINT handler */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigint_handler;
    sigaction(SIGINT, &sa, NULL);

    printf("PING %s: %d data bytes\n", dest_str,
           (int)(PING_PKT_SIZE - sizeof(struct icmphdr)));

    /* Use PID as ICMP identifier */
    uint16_t ping_id = (uint16_t)(getpid() & 0xFFFF);

    /* Send pings */
    for (int seq = 1; seq <= count && g_running; seq++) {
        send_ping(sockfd, &dest, ping_id, (uint16_t)seq);

        /* Wait before next ping (unless it's the last one) */
        if (seq < count && g_running) {
            usleep(PING_INTERVAL_US);
        }
    }

    /* Print statistics */
    print_stats();

    close(sockfd);
    return (g_packets_received > 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
