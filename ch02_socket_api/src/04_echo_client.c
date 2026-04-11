/*
 * 04_echo_client.c - TCP Echo Client
 *
 * Compile: gcc -Wall -Wextra -g -o 04_echo_client 04_echo_client.c
 * Run:     ./04_echo_client [server_ip] [port]
 *          Default: 127.0.0.1:9000
 *
 * Reads lines from stdin, sends to server, prints the echo response.
 * Type "quit" to exit.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define DEFAULT_IP   "127.0.0.1"
#define DEFAULT_PORT 9000
#define BUF_SIZE     4096

/*
 * Receive exactly 'expected' bytes (handles partial reads).
 * Returns total bytes received, or -1 on error, or 0 if connection closed.
 */
static ssize_t recv_all(int fd, char *buf, size_t expected)
{
    size_t total = 0;

    while (total < expected) {
        ssize_t n = recv(fd, buf + total, expected - total, 0);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return 0;  /* server closed connection */
        total += n;
    }
    return (ssize_t)total;
}

/*
 * Send all bytes, handling partial writes.
 * Returns total bytes sent, or -1 on error.
 */
static ssize_t send_all(int fd, const char *buf, size_t len)
{
    size_t total = 0;

    while (total < len) {
        ssize_t n = send(fd, buf + total, len - total, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        total += n;
    }
    return (ssize_t)total;
}

int main(int argc, char *argv[])
{
    const char *server_ip = DEFAULT_IP;
    int server_port = DEFAULT_PORT;

    if (argc > 1)
        server_ip = argv[1];
    if (argc > 2)
        server_port = atoi(argv[2]);

    /* Step 1: Create TCP socket */
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    /* Step 2: Set up server address */
    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port   = htons(server_port);

    if (inet_pton(AF_INET, server_ip, &serv_addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid server address: %s\n", server_ip);
        close(sockfd);
        exit(EXIT_FAILURE);
    }

    /* Step 3: Connect to server */
    printf("Connecting to %s:%d ...\n", server_ip, server_port);

    if (connect(sockfd, (struct sockaddr *)&serv_addr,
                sizeof(serv_addr)) < 0) {
        perror("connect");
        close(sockfd);
        exit(EXIT_FAILURE);
    }

    printf("Connected! Type messages and press Enter. Type \"quit\" to exit.\n");

    /* Step 4: Interactive send/receive loop */
    char input[BUF_SIZE];
    char recvbuf[BUF_SIZE];

    while (1) {
        printf("> ");
        fflush(stdout);

        /* Read line from stdin */
        if (fgets(input, sizeof(input), stdin) == NULL) {
            printf("\nEOF on stdin, exiting.\n");
            break;
        }

        /* Remove trailing newline */
        size_t len = strlen(input);
        if (len > 0 && input[len - 1] == '\n') {
            input[--len] = '\0';
        }

        /* Check for quit command */
        if (strcmp(input, "quit") == 0) {
            printf("Quitting.\n");
            break;
        }

        if (len == 0)
            continue;  /* skip empty input */

        /* Send the message to server */
        if (send_all(sockfd, input, len) < 0) {
            perror("send");
            break;
        }

        /* Receive the echo response */
        ssize_t nrecv = recv_all(sockfd, recvbuf, len);
        if (nrecv < 0) {
            perror("recv");
            break;
        }
        if (nrecv == 0) {
            printf("Server closed the connection.\n");
            break;
        }

        recvbuf[nrecv] = '\0';
        printf("Echo: %s\n", recvbuf);

        /* Verify the echo matches */
        if (strcmp(input, recvbuf) != 0) {
            fprintf(stderr, "WARNING: echo mismatch!\n");
            fprintf(stderr, "  Sent: \"%s\"\n", input);
            fprintf(stderr, "  Got:  \"%s\"\n", recvbuf);
        }
    }

    close(sockfd);
    printf("Connection closed.\n");
    return 0;
}
