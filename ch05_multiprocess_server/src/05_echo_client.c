/*
 * 05_echo_client.c - Standard echo client for testing the multi-process server
 *
 * Usage: ./05_echo_client [server_ip] [port]
 *        Defaults: 127.0.0.1, 9000
 *
 * Reads lines from stdin, sends to server, prints echoed response.
 * Type Ctrl+D (EOF) or "quit" to disconnect.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define DEFAULT_IP   "127.0.0.1"
#define DEFAULT_PORT 9000
#define BUF_SIZE     4096

int main(int argc, char *argv[])
{
    const char *server_ip = DEFAULT_IP;
    int port = DEFAULT_PORT;

    if (argc > 1) server_ip = argv[1];
    if (argc > 2) {
        port = atoi(argv[2]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[2]);
            return 1;
        }
    }

    /* Create socket */
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return 1;
    }

    /* Connect to server */
    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port   = htons((uint16_t)port);

    if (inet_pton(AF_INET, server_ip, &server_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid address: %s\n", server_ip);
        close(sockfd);
        return 1;
    }

    if (connect(sockfd, (struct sockaddr *)&server_addr,
                sizeof(server_addr)) < 0) {
        perror("connect");
        close(sockfd);
        return 1;
    }

    printf("Connected to %s:%d\n", server_ip, port);
    printf("Type messages to echo (Ctrl+D or 'quit' to exit):\n");

    char send_buf[BUF_SIZE];
    char recv_buf[BUF_SIZE];

    while (1) {
        printf("> ");
        fflush(stdout);

        /* Read a line from stdin */
        if (fgets(send_buf, sizeof(send_buf), stdin) == NULL) {
            printf("\n[EOF] Disconnecting.\n");
            break;
        }

        /* Remove trailing newline for "quit" comparison, but send it as-is */
        size_t len = strlen(send_buf);
        if (len == 0)
            continue;

        /* Check for quit command */
        char temp[BUF_SIZE];
        strncpy(temp, send_buf, sizeof(temp) - 1);
        temp[sizeof(temp) - 1] = '\0';
        /* Strip trailing newline for comparison */
        size_t tlen = strlen(temp);
        if (tlen > 0 && temp[tlen - 1] == '\n')
            temp[tlen - 1] = '\0';
        if (strcmp(temp, "quit") == 0) {
            printf("[Quit] Disconnecting.\n");
            break;
        }

        /* Send to server */
        ssize_t sent = write(sockfd, send_buf, len);
        if (sent < 0) {
            perror("write");
            break;
        }

        /* Receive echo response */
        ssize_t n = read(sockfd, recv_buf, sizeof(recv_buf) - 1);
        if (n < 0) {
            perror("read");
            break;
        }
        if (n == 0) {
            printf("[Server closed connection]\n");
            break;
        }

        recv_buf[n] = '\0';
        printf("Echo: %s", recv_buf);
        /* Add newline if response doesn't end with one */
        if (n > 0 && recv_buf[n - 1] != '\n')
            printf("\n");
    }

    close(sockfd);
    return 0;
}
