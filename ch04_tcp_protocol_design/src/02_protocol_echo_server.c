/*
 * 02_protocol_echo_server.c
 *
 * TCP echo server using length-prefix framing protocol.
 *
 * For each client connection:
 *   - Receive a message (4-byte length header + payload)
 *   - Echo it back using the same protocol framing
 *   - Handle multiple messages per connection
 *   - Detect clean disconnect
 *
 * Usage: ./protocol_echo_server <port>
 */

#include "protocol.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void handle_client(int conn_fd, const char *cli_ip, int cli_port)
{
    printf("[server] Handling client %s:%d\n", cli_ip, cli_port);

    char     buf[MAX_PAYLOAD_SIZE];
    uint32_t msg_len;
    int      msg_count = 0;

    while (1) {
        int ret = recv_message(conn_fd, buf, sizeof(buf), &msg_len);

        if (ret == 0) {
            /* Peer disconnected cleanly */
            printf("[server] Client %s:%d disconnected after %d messages.\n",
                   cli_ip, cli_port, msg_count);
            break;
        }

        if (ret < 0) {
            fprintf(stderr, "[server] Error receiving message from %s:%d\n",
                    cli_ip, cli_port);
            break;
        }

        msg_count++;

        /* Null-terminate for display (safe: buf is MAX_PAYLOAD_SIZE) */
        buf[msg_len] = '\0';
        printf("[server] msg #%d from %s:%d (%u bytes): \"%s\"\n",
               msg_count, cli_ip, cli_port, msg_len, buf);

        /* Echo the message back */
        if (send_message(conn_fd, buf, msg_len) < 0) {
            fprintf(stderr, "[server] Error echoing message to %s:%d\n",
                    cli_ip, cli_port);
            break;
        }
    }

    close(conn_fd);
}

int main(int argc, char *argv[])
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <port>\n", argv[0]);
        return EXIT_FAILURE;
    }

    int port = atoi(argv[1]);

    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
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
        return EXIT_FAILURE;
    }

    if (listen(listen_fd, 5) < 0) {
        perror("listen");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    printf("[server] Echo server listening on port %d (length-prefix protocol)\n",
           port);

    /* Accept clients in a loop (one at a time for simplicity) */
    while (1) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);
        int conn_fd = accept(listen_fd, (struct sockaddr *)&cli_addr, &cli_len);
        if (conn_fd < 0) {
            perror("accept");
            continue;
        }

        char cli_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &cli_addr.sin_addr, cli_ip, sizeof(cli_ip));
        int cli_port = ntohs(cli_addr.sin_port);

        handle_client(conn_fd, cli_ip, cli_port);
    }

    close(listen_fd);
    return 0;
}
