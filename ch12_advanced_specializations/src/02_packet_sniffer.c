/*
 * 02_packet_sniffer.c - Simple packet sniffer using raw sockets
 *
 * Captures and parses network packets at the IP layer.
 * Displays formatted output similar to tcpdump.
 *
 * NOTE: Requires root privileges or CAP_NET_RAW capability.
 *
 * Usage: ./packet_sniffer [-p protocol] [-c count]
 *   -p protocol   Filter by protocol: tcp, udp, icmp, all (default: all)
 *   -c count      Number of packets to capture (default: unlimited)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <netinet/tcp.h>
#include <netinet/udp.h>
#include <netinet/ip_icmp.h>
#include <net/ethernet.h>
#include <linux/if_packet.h>

#define BUFFER_SIZE 65536

/* Protocol filter constants */
#define FILTER_ALL  0
#define FILTER_TCP  IPPROTO_TCP
#define FILTER_UDP  IPPROTO_UDP
#define FILTER_ICMP IPPROTO_ICMP

static volatile int g_running = 1;
static int g_packet_count = 0;

/* ------------------------------------------------------------------ */
/* Signal handler for clean exit                                      */
/* ------------------------------------------------------------------ */
static void sigint_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

/* ------------------------------------------------------------------ */
/* Get current timestamp string                                       */
/* ------------------------------------------------------------------ */
static void get_timestamp(char *buf, size_t bufsize)
{
    struct timespec ts;
    struct tm tm_info;

    clock_gettime(CLOCK_REALTIME, &ts);
    localtime_r(&ts.tv_sec, &tm_info);

    int len = (int)strftime(buf, bufsize, "%H:%M:%S", &tm_info);
    snprintf(buf + len, bufsize - len, ".%06ld", ts.tv_nsec / 1000);
}

/* ------------------------------------------------------------------ */
/* Parse and display TCP header                                       */
/* ------------------------------------------------------------------ */
static void parse_tcp(const uint8_t *data, int len,
                      const char *src_ip, const char *dst_ip)
{
    if (len < (int)sizeof(struct tcphdr)) {
        printf("  [TCP] truncated header\n");
        return;
    }

    const struct tcphdr *tcp = (const struct tcphdr *)data;

    uint16_t src_port = ntohs(tcp->source);
    uint16_t dst_port = ntohs(tcp->dest);
    uint32_t seq_num  = ntohl(tcp->seq);
    uint32_t ack_num  = ntohl(tcp->ack_seq);

    /* Build flags string */
    char flags[32] = {0};
    int fpos = 0;
    flags[fpos++] = '[';
    if (tcp->syn) flags[fpos++] = 'S';
    if (tcp->ack) flags[fpos++] = '.';
    if (tcp->fin) flags[fpos++] = 'F';
    if (tcp->rst) flags[fpos++] = 'R';
    if (tcp->psh) flags[fpos++] = 'P';
    if (tcp->urg) flags[fpos++] = 'U';
    if (fpos == 1) flags[fpos++] = '.';  /* No flags set */
    flags[fpos++] = ']';
    flags[fpos] = '\0';

    int tcp_hdr_len = tcp->doff * 4;
    int payload_len = len - tcp_hdr_len;
    if (payload_len < 0) payload_len = 0;

    char ts[32];
    get_timestamp(ts, sizeof(ts));

    printf("%s IP %s.%u > %s.%u: Flags %s, seq %u, ack %u, "
           "win %u, length %d\n",
           ts, src_ip, src_port, dst_ip, dst_port,
           flags, seq_num, ack_num,
           ntohs(tcp->window), payload_len);
}

/* ------------------------------------------------------------------ */
/* Parse and display UDP header                                       */
/* ------------------------------------------------------------------ */
static void parse_udp(const uint8_t *data, int len,
                      const char *src_ip, const char *dst_ip)
{
    if (len < (int)sizeof(struct udphdr)) {
        printf("  [UDP] truncated header\n");
        return;
    }

    const struct udphdr *udp = (const struct udphdr *)data;

    uint16_t src_port = ntohs(udp->source);
    uint16_t dst_port = ntohs(udp->dest);
    uint16_t udp_len  = ntohs(udp->len);

    char ts[32];
    get_timestamp(ts, sizeof(ts));

    printf("%s IP %s.%u > %s.%u: UDP, length %u\n",
           ts, src_ip, src_port, dst_ip, dst_port,
           udp_len - (uint16_t)sizeof(struct udphdr));
}

/* ------------------------------------------------------------------ */
/* Parse and display ICMP header                                      */
/* ------------------------------------------------------------------ */
static void parse_icmp(const uint8_t *data, int len,
                       const char *src_ip, const char *dst_ip)
{
    if (len < (int)sizeof(struct icmphdr)) {
        printf("  [ICMP] truncated header\n");
        return;
    }

    const struct icmphdr *icmp = (const struct icmphdr *)data;

    const char *type_str;
    switch (icmp->type) {
    case ICMP_ECHOREPLY:    type_str = "echo reply";    break;
    case ICMP_DEST_UNREACH: type_str = "dest unreach";  break;
    case ICMP_ECHO:         type_str = "echo request";  break;
    case ICMP_TIME_EXCEEDED:type_str = "time exceeded"; break;
    case ICMP_REDIRECT:     type_str = "redirect";      break;
    default:                type_str = "unknown";        break;
    }

    char ts[32];
    get_timestamp(ts, sizeof(ts));

    printf("%s IP %s > %s: ICMP %s, type %d, code %d, length %d\n",
           ts, src_ip, dst_ip,
           type_str, icmp->type, icmp->code,
           len);
}

/* ------------------------------------------------------------------ */
/* Parse IP packet                                                    */
/* ------------------------------------------------------------------ */
static void parse_ip_packet(const uint8_t *data, int len, int proto_filter)
{
    if (len < (int)sizeof(struct iphdr)) {
        return;
    }

    const struct iphdr *ip = (const struct iphdr *)data;

    /* Verify IPv4 */
    if (ip->version != 4) {
        return;
    }

    int ip_hdr_len = ip->ihl * 4;
    if (len < ip_hdr_len) {
        return;
    }

    /* Apply protocol filter */
    if (proto_filter != FILTER_ALL && ip->protocol != proto_filter) {
        return;
    }

    /* Extract IP addresses */
    char src_ip[INET_ADDRSTRLEN];
    char dst_ip[INET_ADDRSTRLEN];
    struct in_addr s, d;
    s.s_addr = ip->saddr;
    d.s_addr = ip->daddr;
    inet_ntop(AF_INET, &s, src_ip, sizeof(src_ip));
    inet_ntop(AF_INET, &d, dst_ip, sizeof(dst_ip));

    const uint8_t *transport_data = data + ip_hdr_len;
    int transport_len = len - ip_hdr_len;

    /* Dispatch to protocol-specific parser */
    switch (ip->protocol) {
    case IPPROTO_TCP:
        parse_tcp(transport_data, transport_len, src_ip, dst_ip);
        break;
    case IPPROTO_UDP:
        parse_udp(transport_data, transport_len, src_ip, dst_ip);
        break;
    case IPPROTO_ICMP:
        parse_icmp(transport_data, transport_len, src_ip, dst_ip);
        break;
    default: {
        char ts[32];
        get_timestamp(ts, sizeof(ts));
        printf("%s IP %s > %s: protocol %d, ttl %d, length %d\n",
               ts, src_ip, dst_ip,
               ip->protocol, ip->ttl, ntohs(ip->tot_len));
        break;
    }
    }

    g_packet_count++;
}

/* ------------------------------------------------------------------ */
/* Parse Ethernet frame (when using AF_PACKET)                        */
/* ------------------------------------------------------------------ */
static void parse_ethernet_frame(const uint8_t *data, int len,
                                 int proto_filter)
{
    if (len < (int)sizeof(struct ethhdr)) {
        return;
    }

    const struct ethhdr *eth = (const struct ethhdr *)data;
    uint16_t ether_type = ntohs(eth->h_proto);

    /* Only handle IPv4 frames */
    if (ether_type != ETH_P_IP) {
        return;
    }

    parse_ip_packet(data + sizeof(struct ethhdr),
                    len - sizeof(struct ethhdr),
                    proto_filter);
}

/* ------------------------------------------------------------------ */
/* Usage                                                              */
/* ------------------------------------------------------------------ */
static void usage(const char *prog)
{
    fprintf(stderr, "Usage: %s [-p protocol] [-c count]\n", prog);
    fprintf(stderr, "  -p protocol   tcp, udp, icmp, all (default: all)\n");
    fprintf(stderr, "  -c count      Packet count limit (default: unlimited)\n");
    fprintf(stderr, "\nRequires root or CAP_NET_RAW capability.\n");
    exit(EXIT_FAILURE);
}

/* ------------------------------------------------------------------ */
/* Main                                                               */
/* ------------------------------------------------------------------ */
int main(int argc, char *argv[])
{
    int proto_filter = FILTER_ALL;
    int max_packets = 0;  /* 0 = unlimited */
    int opt;

    while ((opt = getopt(argc, argv, "p:c:h")) != -1) {
        switch (opt) {
        case 'p':
            if (strcmp(optarg, "tcp") == 0)
                proto_filter = FILTER_TCP;
            else if (strcmp(optarg, "udp") == 0)
                proto_filter = FILTER_UDP;
            else if (strcmp(optarg, "icmp") == 0)
                proto_filter = FILTER_ICMP;
            else if (strcmp(optarg, "all") == 0)
                proto_filter = FILTER_ALL;
            else {
                fprintf(stderr, "Unknown protocol: %s\n", optarg);
                usage(argv[0]);
            }
            break;
        case 'c':
            max_packets = atoi(optarg);
            if (max_packets <= 0) {
                fprintf(stderr, "Invalid count: %s\n", optarg);
                exit(EXIT_FAILURE);
            }
            break;
        case 'h':
        default:
            usage(argv[0]);
        }
    }

    /* Create raw socket at link layer to capture all packets */
    int sockfd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (sockfd < 0) {
        /* Fallback: try IP-level raw socket for TCP */
        fprintf(stderr, "AF_PACKET failed, trying AF_INET raw socket...\n");
        sockfd = socket(AF_INET, SOCK_RAW, IPPROTO_TCP);
        if (sockfd < 0) {
            perror("socket (raw) - are you root?");
            exit(EXIT_FAILURE);
        }
        fprintf(stderr, "Warning: AF_INET raw socket can only capture TCP\n");

        /* Capture loop for AF_INET raw socket (no Ethernet header) */
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = sigint_handler;
        sigaction(SIGINT, &sa, NULL);

        printf("Listening for packets (AF_INET, protocol filter: %s)...\n",
               proto_filter == FILTER_ALL ? "all" :
               proto_filter == FILTER_TCP ? "tcp" :
               proto_filter == FILTER_UDP ? "udp" : "icmp");

        uint8_t buffer[BUFFER_SIZE];
        while (g_running) {
            if (max_packets > 0 && g_packet_count >= max_packets)
                break;

            ssize_t n = recvfrom(sockfd, buffer, sizeof(buffer), 0, NULL, NULL);
            if (n < 0) {
                if (errno == EINTR) continue;
                perror("recvfrom");
                break;
            }
            parse_ip_packet(buffer, (int)n, proto_filter);
        }

        printf("\n%d packets captured\n", g_packet_count);
        close(sockfd);
        return EXIT_SUCCESS;
    }

    /* Install signal handler */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigint_handler;
    sigaction(SIGINT, &sa, NULL);

    const char *filter_str;
    switch (proto_filter) {
    case FILTER_TCP:  filter_str = "tcp";  break;
    case FILTER_UDP:  filter_str = "udp";  break;
    case FILTER_ICMP: filter_str = "icmp"; break;
    default:          filter_str = "all";  break;
    }

    printf("Listening for packets (AF_PACKET, protocol filter: %s)...\n",
           filter_str);

    uint8_t buffer[BUFFER_SIZE];

    while (g_running) {
        if (max_packets > 0 && g_packet_count >= max_packets)
            break;

        ssize_t n = recvfrom(sockfd, buffer, sizeof(buffer), 0, NULL, NULL);
        if (n < 0) {
            if (errno == EINTR) continue;
            perror("recvfrom");
            break;
        }

        parse_ethernet_frame(buffer, (int)n, proto_filter);
    }

    printf("\n%d packets captured\n", g_packet_count);
    close(sockfd);
    return EXIT_SUCCESS;
}
