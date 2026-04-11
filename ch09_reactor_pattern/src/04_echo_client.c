/**
 * 04_echo_client.c - Standard echo client
 *
 * Connects to a server, sends lines from stdin, and prints the echoed
 * response.  Useful for testing the reactor echo server.
 *
 * Usage: ./04_echo_client [host] [port]
 *        Defaults: host=127.0.0.1, port=9000
 */

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define BUF_SIZE 4096

int main(int argc, char *argv[])
{
    const char *host = "127.0.0.1";
    int port = 9000;

    if (argc > 1) host = argv[1];
    if (argc > 2) port = atoi(argv[2]);

    printf("=== echo client ===\n");
    printf("connecting to %s:%d ...\n", host, port);

    /* Create socket. */
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return 1;
    }

    /* Connect. */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &addr.sin_addr) <= 0) {
        fprintf(stderr, "invalid address: %s\n", host);
        close(fd);
        return 1;
    }

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        return 1;
    }

    printf("connected! type lines to echo (Ctrl+D to quit):\n\n");

    /* Read-eval-print loop. */
    char send_buf[BUF_SIZE];
    char recv_buf[BUF_SIZE];

    while (fgets(send_buf, sizeof(send_buf), stdin) != NULL) {
        size_t send_len = strlen(send_buf);

        /* Send to server. */
        ssize_t nw = write(fd, send_buf, send_len);
        if (nw < 0) {
            perror("write");
            break;
        }

        /* Read echoed response.
         * For simplicity we assume the echo comes back in one read. */
        ssize_t nr = read(fd, recv_buf, sizeof(recv_buf) - 1);
        if (nr < 0) {
            perror("read");
            break;
        }
        if (nr == 0) {
            printf("server closed connection\n");
            break;
        }

        recv_buf[nr] = '\0';
        printf("echo: %s", recv_buf);

        /* Print a newline if the response doesn't end with one. */
        if (nr > 0 && recv_buf[nr - 1] != '\n')
            printf("\n");
    }

    printf("\nclosing connection...\n");
    close(fd);

    printf("=== echo client done ===\n");
    return 0;
}
