/*
 * 01_sticky_packet_demo.c
 *
 * Demonstrates TCP "sticky packet" (message coalescing) problem.
 *
 * The client sends 100 small messages rapidly with no delay.
 * The server reads whatever is available with recv() and prints it.
 * You will observe that the server often receives multiple messages
 * merged into a single recv() call -- this is the sticky packet problem.
 *
 * Usage:
 *   ./sticky_packet_demo server <port>
 *   ./sticky_packet_demo client <ip> <port>
 */

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define MSG_COUNT    100
#define RECV_BUFSIZE 4096

/* ------------------------------------------------------------------ */
/*  Server: accept one client, receive and print raw data              */
/* ------------------------------------------------------------------ */
static void run_server(int port)
{
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    int opt = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((uint16_t)port);

    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(listen_fd);
        exit(EXIT_FAILURE);
    }

    if (listen(listen_fd, 5) < 0) {
        perror("listen");
        close(listen_fd);
        exit(EXIT_FAILURE);
    }

    printf("[server] Listening on port %d ...\n", port);

    struct sockaddr_in cli_addr;
    socklen_t cli_len = sizeof(cli_addr);
    int conn_fd = accept(listen_fd, (struct sockaddr *)&cli_addr, &cli_len);
    if (conn_fd < 0) {
        perror("accept");
        close(listen_fd);
        exit(EXIT_FAILURE);
    }

    char cli_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &cli_addr.sin_addr, cli_ip, sizeof(cli_ip));
    printf("[server] Client connected from %s:%d\n",
           cli_ip, ntohs(cli_addr.sin_port));

    /* Read and print whatever arrives */
    char buf[RECV_BUFSIZE];
    int  recv_count = 0;
    int  total_bytes = 0;

    while (1) {
        ssize_t n = recv(conn_fd, buf, sizeof(buf) - 1, 0);
        if (n < 0) {
            perror("recv");
            break;
        }
        if (n == 0) {
            printf("[server] Client disconnected.\n");
            break;
        }

        recv_count++;
        total_bytes += (int)n;
        buf[n] = '\0';

        /* Print recv call number, byte count, and the raw content */
        printf("[server] recv #%d (%zd bytes): \"", recv_count, n);

        /* Print with visible newlines */
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n')
                printf("\\n");
            else
                putchar(buf[i]);
        }
        printf("\"\n");
    }

    printf("\n[server] Summary: %d recv() calls received %d total bytes\n",
           recv_count, total_bytes);
    printf("[server] Client sent %d messages -- if recv_count < %d, "
           "sticky packets occurred!\n", MSG_COUNT, MSG_COUNT);

    close(conn_fd);
    close(listen_fd);
}

/* ------------------------------------------------------------------ */
/*  Client: connect and send 100 small messages rapidly                */
/* ------------------------------------------------------------------ */
static void run_client(const char *ip, int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((uint16_t)port);

    if (inet_pton(AF_INET, ip, &addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid address: %s\n", ip);
        close(fd);
        exit(EXIT_FAILURE);
    }

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        exit(EXIT_FAILURE);
    }

    printf("[client] Connected to %s:%d\n", ip, port);
    printf("[client] Sending %d messages with no delay ...\n", MSG_COUNT);

    /* Send many small messages rapidly -- no sleep between sends */
    for (int i = 0; i < MSG_COUNT; i++) {
        char msg[64];
        int  len = snprintf(msg, sizeof(msg), "Hello-%03d\n", i + 1);
        ssize_t sent = send(fd, msg, (size_t)len, 0);
        if (sent < 0) {
            perror("send");
            break;
        }
    }

    printf("[client] All %d messages sent. Closing connection.\n", MSG_COUNT);
    close(fd);
}

/* ------------------------------------------------------------------ */
/*  Main                                                               */
/* ------------------------------------------------------------------ */
int main(int argc, char *argv[])
{
    if (argc < 3) {
        fprintf(stderr, "Usage:\n");
        fprintf(stderr, "  %s server <port>\n", argv[0]);
        fprintf(stderr, "  %s client <ip> <port>\n", argv[0]);
        return EXIT_FAILURE;
    }

    if (strcmp(argv[1], "server") == 0) {
        int port = atoi(argv[2]);
        run_server(port);
    } else if (strcmp(argv[1], "client") == 0) {
        if (argc < 4) {
            fprintf(stderr, "Usage: %s client <ip> <port>\n", argv[0]);
            return EXIT_FAILURE;
        }
        int port = atoi(argv[3]);
        run_client(argv[2], port);
    } else {
        fprintf(stderr, "Unknown mode: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    return 0;
}
