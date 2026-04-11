/*
 * 03_protocol_echo_client.c
 *
 * TCP echo client using length-prefix framing protocol.
 *
 * Reads lines from stdin, sends each as a framed message to the server,
 * receives the echoed message back, and displays it.
 * This demonstrates that message boundaries are preserved with protocol framing.
 *
 * Usage: ./protocol_echo_client <server_ip> <port>
 */

#include "protocol.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int main(int argc, char *argv[])
{
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <server_ip> <port>\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *server_ip = argv[1];
    int         port      = atoi(argv[2]);

    /* Create socket */
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    /* Connect to server */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((uint16_t)port);

    if (inet_pton(AF_INET, server_ip, &addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid address: %s\n", server_ip);
        close(fd);
        return EXIT_FAILURE;
    }

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        return EXIT_FAILURE;
    }

    printf("[client] Connected to %s:%d\n", server_ip, port);
    printf("[client] Type messages to send (Ctrl+D to quit):\n");

    char     input[MAX_PAYLOAD_SIZE];
    char     recv_buf[MAX_PAYLOAD_SIZE];
    uint32_t recv_len;
    int      msg_count = 0;

    while (1) {
        printf("> ");
        fflush(stdout);

        /* Read a line from stdin */
        if (fgets(input, sizeof(input), stdin) == NULL) {
            printf("\n[client] EOF received, disconnecting.\n");
            break;
        }

        /* Remove trailing newline */
        size_t len = strlen(input);
        if (len > 0 && input[len - 1] == '\n') {
            input[len - 1] = '\0';
            len--;
        }

        if (len == 0)
            continue; /* skip empty lines */

        /* Send the message with protocol framing */
        if (send_message(fd, input, (uint32_t)len) < 0) {
            fprintf(stderr, "[client] Error sending message.\n");
            break;
        }

        msg_count++;
        printf("[client] Sent msg #%d (%zu bytes)\n", msg_count, len);

        /* Receive the echoed message */
        int ret = recv_message(fd, recv_buf, sizeof(recv_buf), &recv_len);
        if (ret == 0) {
            printf("[client] Server disconnected.\n");
            break;
        }
        if (ret < 0) {
            fprintf(stderr, "[client] Error receiving echo.\n");
            break;
        }

        /* Display the echoed message */
        recv_buf[recv_len] = '\0';
        printf("[client] Echo #%d (%u bytes): \"%s\"\n",
               msg_count, recv_len, recv_buf);
        printf("[client] Boundary preserved: %s\n",
               (recv_len == (uint32_t)len &&
                memcmp(input, recv_buf, len) == 0) ? "YES" : "NO");
    }

    close(fd);
    printf("[client] Done. Exchanged %d messages.\n", msg_count);
    return 0;
}
