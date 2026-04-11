/*
 * 04_udp_chat_server.c - UDP Chat Room Server
 *
 * Features:
 *   - Maintains a client list (array of sockaddr_in, max 32 clients)
 *   - Broadcasts messages to all clients except the sender
 *   - Supports JOIN/LEAVE/CHAT message types using the chat protocol
 *   - Removes inactive clients via optional timeout (60 seconds)
 *   - Single-threaded event loop using a single UDP socket
 *
 * Usage: ./04_udp_chat_server [port]
 *   Default port: 9900 (CHAT_PORT from chat_protocol.h)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#include "chat_protocol.h"

#define INACTIVE_TIMEOUT 60  /* seconds: remove client after this long without activity */

/* Client tracking structure */
struct client_entry {
    int                active;
    struct sockaddr_in addr;
    char               name[MAX_NAME_LEN];
    time_t             last_seen;
};

static struct client_entry g_clients[MAX_CLIENTS];
static int                 g_num_clients = 0;
static volatile sig_atomic_t g_running = 1;

static void signal_handler(int signo)
{
    (void)signo;
    g_running = 0;
}

/*
 * find_client - Look up a client by their socket address.
 * Returns the index in g_clients, or -1 if not found.
 */
static int find_client(const struct sockaddr_in *addr)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (g_clients[i].active &&
            g_clients[i].addr.sin_addr.s_addr == addr->sin_addr.s_addr &&
            g_clients[i].addr.sin_port == addr->sin_port) {
            return i;
        }
    }
    return -1;
}

/*
 * add_client - Register a new client.
 * Returns the index on success, -1 if the client list is full.
 */
static int add_client(const struct sockaddr_in *addr, const char *name)
{
    /* Check if already registered */
    int idx = find_client(addr);
    if (idx >= 0) {
        /* Update name and last_seen */
        strncpy(g_clients[idx].name, name, MAX_NAME_LEN - 1);
        g_clients[idx].name[MAX_NAME_LEN - 1] = '\0';
        g_clients[idx].last_seen = time(NULL);
        return idx;
    }

    /* Find an empty slot */
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!g_clients[i].active) {
            g_clients[i].active = 1;
            g_clients[i].addr   = *addr;
            strncpy(g_clients[i].name, name, MAX_NAME_LEN - 1);
            g_clients[i].name[MAX_NAME_LEN - 1] = '\0';
            g_clients[i].last_seen = time(NULL);
            g_num_clients++;
            return i;
        }
    }

    return -1;  /* Full */
}

/*
 * remove_client - Remove a client by index.
 */
static void remove_client(int idx)
{
    if (idx >= 0 && idx < MAX_CLIENTS && g_clients[idx].active) {
        g_clients[idx].active = 0;
        g_num_clients--;
    }
}

/*
 * broadcast_message - Send a packet to all active clients except the sender.
 * If exclude_addr is NULL, send to all clients.
 */
static void broadcast_message(int sockfd, const uint8_t *pkt, int pkt_len,
                              const struct sockaddr_in *exclude_addr)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!g_clients[i].active)
            continue;

        /* Skip the sender */
        if (exclude_addr &&
            g_clients[i].addr.sin_addr.s_addr == exclude_addr->sin_addr.s_addr &&
            g_clients[i].addr.sin_port == exclude_addr->sin_port) {
            continue;
        }

        ssize_t sent = sendto(sockfd, pkt, (size_t)pkt_len, 0,
                              (struct sockaddr *)&g_clients[i].addr,
                              sizeof(g_clients[i].addr));
        if (sent < 0) {
            /* If sending fails, don't crash - the client may have gone away */
            char ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &g_clients[i].addr.sin_addr, ip, sizeof(ip));
            fprintf(stderr, "Warning: sendto %s:%u failed: %s\n",
                    ip, ntohs(g_clients[i].addr.sin_port), strerror(errno));
        }
    }
}

/*
 * addr_to_str - Format a sockaddr_in as "ip:port" for logging.
 */
static void addr_to_str(const struct sockaddr_in *addr, char *buf, size_t buflen)
{
    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &addr->sin_addr, ip, sizeof(ip));
    snprintf(buf, buflen, "%s:%u", ip, ntohs(addr->sin_port));
}

/*
 * cleanup_inactive - Remove clients that have been inactive too long.
 */
static void cleanup_inactive(int sockfd)
{
    time_t now = time(NULL);

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!g_clients[i].active)
            continue;

        if (now - g_clients[i].last_seen > INACTIVE_TIMEOUT) {
            char addr_str[64];
            addr_to_str(&g_clients[i].addr, addr_str, sizeof(addr_str));
            printf("[Server] Removing inactive client: %s (%s)\n",
                   g_clients[i].name, addr_str);

            /* Broadcast a server-generated LEAVE notification */
            uint8_t pkt[MAX_PACKET_SIZE];
            char notice[MAX_MSG_LEN];
            snprintf(notice, sizeof(notice), "%s timed out", g_clients[i].name);
            int pkt_len = build_packet(pkt, MSG_LEAVE, "server",
                                       notice, (uint16_t)strlen(notice));
            if (pkt_len > 0)
                broadcast_message(sockfd, pkt, pkt_len, &g_clients[i].addr);

            remove_client(i);
        }
    }
}

/*
 * handle_join - Process a JOIN message.
 */
static void handle_join(int sockfd, const struct chat_header *hdr,
                        const struct sockaddr_in *cli_addr)
{
    char addr_str[64];
    addr_to_str(cli_addr, addr_str, sizeof(addr_str));

    int idx = add_client(cli_addr, hdr->sender_name);
    if (idx < 0) {
        printf("[Server] Client list full, rejecting %s from %s\n",
               hdr->sender_name, addr_str);
        return;
    }

    printf("[Server] %s joined from %s (slot %d, total: %d)\n",
           hdr->sender_name, addr_str, idx, g_num_clients);

    /* Broadcast join notification to all other clients */
    uint8_t pkt[MAX_PACKET_SIZE];
    char notice[MAX_MSG_LEN];
    snprintf(notice, sizeof(notice), "%s has joined the chat!", hdr->sender_name);
    int pkt_len = build_packet(pkt, MSG_JOIN, hdr->sender_name,
                               notice, (uint16_t)strlen(notice));
    if (pkt_len > 0)
        broadcast_message(sockfd, pkt, pkt_len, cli_addr);
}

/*
 * handle_leave - Process a LEAVE message.
 */
static void handle_leave(int sockfd, const struct chat_header *hdr,
                         const struct sockaddr_in *cli_addr)
{
    char addr_str[64];
    addr_to_str(cli_addr, addr_str, sizeof(addr_str));

    int idx = find_client(cli_addr);
    if (idx >= 0) {
        printf("[Server] %s left from %s (slot %d, remaining: %d)\n",
               g_clients[idx].name, addr_str, idx, g_num_clients - 1);
        remove_client(idx);
    } else {
        printf("[Server] LEAVE from unknown client %s\n", addr_str);
    }

    /* Broadcast leave notification */
    uint8_t pkt[MAX_PACKET_SIZE];
    char notice[MAX_MSG_LEN];
    snprintf(notice, sizeof(notice), "%s has left the chat.", hdr->sender_name);
    int pkt_len = build_packet(pkt, MSG_LEAVE, hdr->sender_name,
                               notice, (uint16_t)strlen(notice));
    if (pkt_len > 0)
        broadcast_message(sockfd, pkt, pkt_len, cli_addr);
}

/*
 * handle_chat - Process a CHAT message: broadcast to all other clients.
 */
static void handle_chat(int sockfd, const struct chat_header *hdr,
                        const uint8_t *data, uint16_t data_len,
                        const struct sockaddr_in *cli_addr)
{
    int idx = find_client(cli_addr);
    if (idx < 0) {
        /* Unknown sender - silently ignore or auto-register */
        char addr_str[64];
        addr_to_str(cli_addr, addr_str, sizeof(addr_str));
        printf("[Server] CHAT from unknown client %s, ignoring\n", addr_str);
        return;
    }

    /* Update last seen time */
    g_clients[idx].last_seen = time(NULL);

    /* Log the message (truncate for display) */
    char display[128];
    int dlen = data_len < (sizeof(display) - 1) ? data_len : (int)(sizeof(display) - 1);
    memcpy(display, data, (size_t)dlen);
    display[dlen] = '\0';
    printf("[Server] <%s> %s\n", hdr->sender_name, display);

    /* Forward the complete packet to all other clients */
    uint8_t pkt[MAX_PACKET_SIZE];
    int pkt_len = build_packet(pkt, MSG_CHAT, hdr->sender_name,
                               data, data_len);
    if (pkt_len > 0)
        broadcast_message(sockfd, pkt, pkt_len, cli_addr);
}

int main(int argc, char *argv[])
{
    int port = CHAT_PORT;

    if (argc > 1) {
        port = atoi(argv[1]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[1]);
            return EXIT_FAILURE;
        }
    }

    /* Signal handling for graceful shutdown */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* Initialize client list */
    memset(g_clients, 0, sizeof(g_clients));

    /* Create UDP socket */
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    int optval = 1;
    setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family      = AF_INET;
    serv_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    serv_addr.sin_port        = htons((uint16_t)port);

    if (bind(sockfd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("bind");
        close(sockfd);
        return EXIT_FAILURE;
    }

    printf("=== UDP Chat Server ===\n");
    printf("Listening on port %d (max %d clients)\n", port, MAX_CLIENTS);
    printf("Press Ctrl+C to stop.\n\n");

    /*
     * Set a receive timeout so we can periodically clean up inactive clients.
     * recvfrom will return EAGAIN/EWOULDBLOCK after this timeout.
     */
    struct timeval tv = { .tv_sec = 10, .tv_usec = 0 };
    setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    uint8_t buf[MAX_PACKET_SIZE];

    while (g_running) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);

        ssize_t n = recvfrom(sockfd, buf, sizeof(buf), 0,
                             (struct sockaddr *)&cli_addr, &cli_len);

        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                /* Timeout: perform periodic cleanup */
                cleanup_inactive(sockfd);
                continue;
            }
            perror("recvfrom");
            break;
        }

        /* Parse the received packet */
        struct chat_header hdr;
        const uint8_t *data = NULL;
        uint16_t data_len = 0;

        if (parse_packet(buf, (int)n, &hdr, &data, &data_len) < 0) {
            char addr_str[64];
            addr_to_str(&cli_addr, addr_str, sizeof(addr_str));
            printf("[Server] Malformed packet from %s (%zd bytes), ignoring\n",
                   addr_str, n);
            continue;
        }

        /* Dispatch based on message type */
        switch (hdr.msg_type) {
        case MSG_JOIN:
            handle_join(sockfd, &hdr, &cli_addr);
            break;

        case MSG_LEAVE:
            handle_leave(sockfd, &hdr, &cli_addr);
            break;

        case MSG_CHAT:
            handle_chat(sockfd, &hdr, data, data_len, &cli_addr);
            break;

        default:
            printf("[Server] Unknown message type: %u\n", hdr.msg_type);
            break;
        }
    }

    printf("\n[Server] Shutting down. Active clients: %d\n", g_num_clients);
    close(sockfd);

    return EXIT_SUCCESS;
}
