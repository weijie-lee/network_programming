/*
 * 05_echo_client.c - Standard echo client for testing epoll servers
 *
 * Reads lines from stdin, sends to server, prints echoed response.
 * Supports both interactive and piped input.
 *
 * Usage: ./05_echo_client <server_ip> <port>
 *   e.g. ./05_echo_client 127.0.0.1 9004
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define BUF_SIZE 4096

int main(int argc, char *argv[])
{
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <server_ip> <port>\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *server_ip = argv[1];
    int port = atoi(argv[2]);

    /* Create socket */
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    /* Connect to server */
    struct sockaddr_in server_addr = {0};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port   = htons(port);
    if (inet_pton(AF_INET, server_ip, &server_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid address: %s\n", server_ip);
        close(sockfd);
        return EXIT_FAILURE;
    }

    if (connect(sockfd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("connect");
        close(sockfd);
        return EXIT_FAILURE;
    }

    printf("Connected to %s:%d\n", server_ip, port);
    printf("Type messages to send (Ctrl+D to quit):\n");

    char send_buf[BUF_SIZE];
    char recv_buf[BUF_SIZE];

    while (1) {
        /* Read a line from stdin */
        printf("> ");
        fflush(stdout);

        if (fgets(send_buf, sizeof(send_buf), stdin) == NULL) {
            printf("\nEOF received, closing connection.\n");
            break;
        }

        size_t len = strlen(send_buf);
        if (len == 0) continue;

        /* Remove trailing newline for display, but send it as-is */
        /* Send the data */
        ssize_t total_sent = 0;
        while (total_sent < (ssize_t)len) {
            ssize_t n = write(sockfd, send_buf + total_sent, len - total_sent);
            if (n < 0) {
                if (errno == EINTR) continue;
                perror("write");
                goto cleanup;
            }
            total_sent += n;
        }

        /* Receive echo response */
        ssize_t total_recv = 0;
        while (total_recv < (ssize_t)len) {
            ssize_t n = read(sockfd, recv_buf + total_recv, len - total_recv);
            if (n < 0) {
                if (errno == EINTR) continue;
                perror("read");
                goto cleanup;
            }
            if (n == 0) {
                printf("Server closed connection.\n");
                goto cleanup;
            }
            total_recv += n;
        }

        recv_buf[total_recv] = '\0';
        printf("Echo: %s", recv_buf);

        /* Verify echo correctness */
        if (memcmp(send_buf, recv_buf, len) == 0) {
            printf("  [OK]\n");
        } else {
            printf("  [MISMATCH!]\n");
        }
    }

cleanup:
    close(sockfd);
    printf("Connection closed.\n");
    return 0;
}
