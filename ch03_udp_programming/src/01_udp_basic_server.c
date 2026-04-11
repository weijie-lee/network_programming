/*
 * 01_udp_basic_server.c - Basic UDP Echo Server
 *
 * Demonstrates:
 *   - Creating a UDP (SOCK_DGRAM) socket
 *   - Binding to a port with bind()
 *   - Receiving datagrams with recvfrom()
 *   - Echoing back with sendto()
 *   - Printing the sender's address for each datagram
 *   - No connection establishment needed
 *
 * Usage: ./01_udp_basic_server [port]
 *   Default port: 9800
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#define DEFAULT_PORT 9800
#define BUF_SIZE     2048

static volatile sig_atomic_t g_running = 1;

static void signal_handler(int signo)
{
    (void)signo;
    g_running = 0;
}

int main(int argc, char *argv[])
{
    int port = DEFAULT_PORT;

    if (argc > 1) {
        port = atoi(argv[1]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[1]);
            return EXIT_FAILURE;
        }
    }

    /* Install signal handlers for graceful shutdown */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* Create a UDP socket */
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    /* Allow address reuse to avoid "Address already in use" on restart */
    int optval = 1;
    if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval)) < 0) {
        perror("setsockopt(SO_REUSEADDR)");
        close(sockfd);
        return EXIT_FAILURE;
    }

    /* Bind to the specified port on all interfaces */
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

    printf("UDP Echo Server listening on port %d\n", port);
    printf("Press Ctrl+C to stop.\n\n");

    char buf[BUF_SIZE];
    unsigned long pkt_count = 0;

    while (g_running) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);

        /*
         * recvfrom() blocks until a datagram arrives.
         * cli_addr is filled with the sender's address.
         * Each call returns exactly one complete datagram.
         */
        ssize_t n = recvfrom(sockfd, buf, sizeof(buf) - 1, 0,
                             (struct sockaddr *)&cli_addr, &cli_len);

        if (n < 0) {
            if (errno == EINTR)
                continue;  /* Interrupted by signal, check g_running */
            perror("recvfrom");
            break;
        }

        pkt_count++;
        buf[n] = '\0';  /* Null-terminate for printing */

        /* Extract sender information */
        char cli_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &cli_addr.sin_addr, cli_ip, sizeof(cli_ip));
        uint16_t cli_port = ntohs(cli_addr.sin_port);

        printf("[#%lu] Received %zd bytes from %s:%u: \"%s\"\n",
               pkt_count, n, cli_ip, cli_port, buf);

        /*
         * Echo the data back to the sender.
         * sendto() does not require a connection; we use the address
         * we received from recvfrom().
         */
        ssize_t sent = sendto(sockfd, buf, (size_t)n, 0,
                              (struct sockaddr *)&cli_addr, cli_len);
        if (sent < 0) {
            perror("sendto");
            /* Non-fatal: continue serving other clients */
        } else {
            printf("[#%lu] Echoed %zd bytes back to %s:%u\n",
                   pkt_count, sent, cli_ip, cli_port);
        }
    }

    printf("\nShutting down. Total datagrams processed: %lu\n", pkt_count);
    close(sockfd);

    return EXIT_SUCCESS;
}
