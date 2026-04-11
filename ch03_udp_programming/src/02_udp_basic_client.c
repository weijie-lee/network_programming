/*
 * 02_udp_basic_client.c - Basic UDP Client
 *
 * Demonstrates:
 *   - Sending UDP datagrams with sendto() (no connect needed)
 *   - Receiving echoed replies with recvfrom()
 *   - Optional use of connect() on a UDP socket
 *   - Showing the difference between connected and unconnected UDP
 *
 * Usage: ./02_udp_basic_client [server_ip] [port]
 *   Default: 127.0.0.1:9800
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <poll.h>

#define DEFAULT_SERVER "127.0.0.1"
#define DEFAULT_PORT   9800
#define BUF_SIZE       2048
#define RECV_TIMEOUT   3000  /* milliseconds */

/*
 * demo_unconnected - Send and receive using sendto/recvfrom
 * without calling connect(). Each sendto must specify the destination.
 */
static int demo_unconnected(const char *server_ip, int port)
{
    printf("=== Demo 1: Unconnected UDP (sendto/recvfrom) ===\n\n");

    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return -1;
    }

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port   = htons((uint16_t)port);
    if (inet_pton(AF_INET, server_ip, &serv_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid server address: %s\n", server_ip);
        close(sockfd);
        return -1;
    }

    const char *messages[] = {
        "Hello from unconnected UDP!",
        "Second message",
        "Third and final message"
    };
    int num_msgs = sizeof(messages) / sizeof(messages[0]);

    for (int i = 0; i < num_msgs; i++) {
        size_t msg_len = strlen(messages[i]);

        /*
         * sendto() requires the destination address each time.
         * This is the normal UDP usage pattern without connect().
         */
        ssize_t sent = sendto(sockfd, messages[i], msg_len, 0,
                              (struct sockaddr *)&serv_addr, sizeof(serv_addr));
        if (sent < 0) {
            perror("sendto");
            close(sockfd);
            return -1;
        }
        printf("Sent (%zd bytes): \"%s\"\n", sent, messages[i]);

        /* Wait for the echo reply with a timeout */
        struct pollfd pfd = { .fd = sockfd, .events = POLLIN };
        int ret = poll(&pfd, 1, RECV_TIMEOUT);
        if (ret < 0) {
            perror("poll");
            close(sockfd);
            return -1;
        }
        if (ret == 0) {
            printf("  Timeout waiting for reply.\n");
            continue;
        }

        char buf[BUF_SIZE];
        struct sockaddr_in from_addr;
        socklen_t from_len = sizeof(from_addr);

        ssize_t n = recvfrom(sockfd, buf, sizeof(buf) - 1, 0,
                             (struct sockaddr *)&from_addr, &from_len);
        if (n < 0) {
            perror("recvfrom");
            close(sockfd);
            return -1;
        }
        buf[n] = '\0';

        char from_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
        printf("  Echo from %s:%u (%zd bytes): \"%s\"\n\n",
               from_ip, ntohs(from_addr.sin_port), n, buf);
    }

    close(sockfd);
    return 0;
}

/*
 * demo_connected - Use connect() on a UDP socket, then use send/recv.
 * connect() on UDP does NOT create a real connection; it just:
 *   1. Sets the default destination for send()/write()
 *   2. Filters incoming datagrams to only those from the connected peer
 *   3. Enables receipt of ICMP errors (e.g., port unreachable)
 */
static int demo_connected(const char *server_ip, int port)
{
    printf("=== Demo 2: Connected UDP (connect + send/recv) ===\n\n");

    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return -1;
    }

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port   = htons((uint16_t)port);
    if (inet_pton(AF_INET, server_ip, &serv_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid server address: %s\n", server_ip);
        close(sockfd);
        return -1;
    }

    /*
     * connect() on a UDP socket: no handshake occurs, but the kernel
     * records the peer address for subsequent send()/recv() calls.
     */
    if (connect(sockfd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("connect");
        close(sockfd);
        return -1;
    }
    printf("Connected UDP socket to %s:%d\n", server_ip, port);
    printf("  (No handshake occurred - this just sets the default peer)\n\n");

    const char *messages[] = {
        "Hello from connected UDP!",
        "Now using send() instead of sendto()",
        "connect() also enables ICMP error reporting"
    };
    int num_msgs = sizeof(messages) / sizeof(messages[0]);

    for (int i = 0; i < num_msgs; i++) {
        size_t msg_len = strlen(messages[i]);

        /*
         * send() works because we called connect() - no need to specify
         * the destination address each time.
         */
        ssize_t sent = send(sockfd, messages[i], msg_len, 0);
        if (sent < 0) {
            perror("send");
            close(sockfd);
            return -1;
        }
        printf("Sent (%zd bytes): \"%s\"\n", sent, messages[i]);

        /* Wait for the echo reply with a timeout */
        struct pollfd pfd = { .fd = sockfd, .events = POLLIN };
        int ret = poll(&pfd, 1, RECV_TIMEOUT);
        if (ret < 0) {
            perror("poll");
            close(sockfd);
            return -1;
        }
        if (ret == 0) {
            printf("  Timeout waiting for reply.\n");
            continue;
        }

        char buf[BUF_SIZE];

        /*
         * recv() works on connected UDP sockets.
         * Only datagrams from the connected peer are delivered.
         */
        ssize_t n = recv(sockfd, buf, sizeof(buf) - 1, 0);
        if (n < 0) {
            /*
             * On a connected UDP socket, ICMP errors are reported.
             * For example, ECONNREFUSED if the server port is unreachable.
             */
            perror("recv (connected UDP may report ICMP errors)");
            close(sockfd);
            return -1;
        }
        buf[n] = '\0';
        printf("  Echo (%zd bytes): \"%s\"\n\n", n, buf);
    }

    /*
     * Disconnect a connected UDP socket by connecting to AF_UNSPEC.
     * This returns the socket to the unconnected state.
     */
    struct sockaddr_in unspec;
    memset(&unspec, 0, sizeof(unspec));
    unspec.sin_family = AF_UNSPEC;
    connect(sockfd, (struct sockaddr *)&unspec, sizeof(unspec));
    printf("Disconnected UDP socket (back to unconnected state).\n");

    close(sockfd);
    return 0;
}

int main(int argc, char *argv[])
{
    const char *server_ip = DEFAULT_SERVER;
    int port = DEFAULT_PORT;

    if (argc > 1)
        server_ip = argv[1];
    if (argc > 2) {
        port = atoi(argv[2]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[2]);
            return EXIT_FAILURE;
        }
    }

    printf("UDP Client - Target server: %s:%d\n\n", server_ip, port);

    /* Demo 1: Unconnected UDP */
    if (demo_unconnected(server_ip, port) < 0) {
        fprintf(stderr, "Warning: Unconnected demo failed (is the server running?)\n\n");
    }

    /* Demo 2: Connected UDP */
    if (demo_connected(server_ip, port) < 0) {
        fprintf(stderr, "Warning: Connected demo failed (is the server running?)\n\n");
    }

    printf("All demos complete.\n");
    return EXIT_SUCCESS;
}
