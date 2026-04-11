/*
 * 05_udp_chat_client.c - UDP Chat Room Client
 *
 * Features:
 *   - Sends JOIN on start with a user-specified nickname
 *   - Uses select() to multiplex between stdin and the UDP socket
 *   - Sends typed messages as CHAT type
 *   - Displays received messages with sender name and type
 *   - Sends LEAVE on quit (Ctrl+D or "quit" command)
 *
 * Usage: ./05_udp_chat_client <nickname> [server_ip] [port]
 *   Default server: 127.0.0.1:9900
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/select.h>

#include "chat_protocol.h"

#define DEFAULT_SERVER "127.0.0.1"
#define INPUT_BUF_SIZE 1024

static volatile sig_atomic_t g_running = 1;

static void signal_handler(int signo)
{
    (void)signo;
    g_running = 0;
}

/*
 * send_join - Send a JOIN message to the server.
 */
static int send_join(int sockfd, const struct sockaddr_in *serv_addr,
                     const char *nickname)
{
    uint8_t pkt[MAX_PACKET_SIZE];
    int pkt_len = build_packet(pkt, MSG_JOIN, nickname, NULL, 0);
    if (pkt_len < 0)
        return -1;

    ssize_t sent = sendto(sockfd, pkt, (size_t)pkt_len, 0,
                          (struct sockaddr *)serv_addr, sizeof(*serv_addr));
    if (sent < 0) {
        perror("sendto (JOIN)");
        return -1;
    }
    return 0;
}

/*
 * send_leave - Send a LEAVE message to the server.
 */
static int send_leave(int sockfd, const struct sockaddr_in *serv_addr,
                      const char *nickname)
{
    uint8_t pkt[MAX_PACKET_SIZE];
    int pkt_len = build_packet(pkt, MSG_LEAVE, nickname, NULL, 0);
    if (pkt_len < 0)
        return -1;

    ssize_t sent = sendto(sockfd, pkt, (size_t)pkt_len, 0,
                          (struct sockaddr *)serv_addr, sizeof(*serv_addr));
    if (sent < 0) {
        perror("sendto (LEAVE)");
        return -1;
    }
    return 0;
}

/*
 * send_chat - Send a CHAT message to the server.
 */
static int send_chat(int sockfd, const struct sockaddr_in *serv_addr,
                     const char *nickname, const char *message)
{
    uint8_t pkt[MAX_PACKET_SIZE];
    uint16_t msg_len = (uint16_t)strlen(message);
    if (msg_len > MAX_MSG_LEN)
        msg_len = MAX_MSG_LEN;

    int pkt_len = build_packet(pkt, MSG_CHAT, nickname, message, msg_len);
    if (pkt_len < 0)
        return -1;

    ssize_t sent = sendto(sockfd, pkt, (size_t)pkt_len, 0,
                          (struct sockaddr *)serv_addr, sizeof(*serv_addr));
    if (sent < 0) {
        perror("sendto (CHAT)");
        return -1;
    }
    return 0;
}

/*
 * handle_server_message - Process a message received from the server.
 */
static void handle_server_message(const uint8_t *buf, int buf_len)
{
    struct chat_header hdr;
    const uint8_t *data = NULL;
    uint16_t data_len = 0;

    if (parse_packet(buf, buf_len, &hdr, &data, &data_len) < 0) {
        printf("[!] Received malformed packet (%d bytes)\n", buf_len);
        return;
    }

    switch (hdr.msg_type) {
    case MSG_JOIN: {
        /* Display join notification */
        char text[MAX_MSG_LEN + 1];
        int tlen = data_len < MAX_MSG_LEN ? data_len : MAX_MSG_LEN;
        memcpy(text, data, (size_t)tlen);
        text[tlen] = '\0';
        printf("*** %s\n", text);
        break;
    }

    case MSG_LEAVE: {
        /* Display leave notification */
        char text[MAX_MSG_LEN + 1];
        int tlen = data_len < MAX_MSG_LEN ? data_len : MAX_MSG_LEN;
        memcpy(text, data, (size_t)tlen);
        text[tlen] = '\0';
        printf("*** %s\n", text);
        break;
    }

    case MSG_CHAT: {
        /* Display chat message with sender name */
        char text[MAX_MSG_LEN + 1];
        int tlen = data_len < MAX_MSG_LEN ? data_len : MAX_MSG_LEN;
        memcpy(text, data, (size_t)tlen);
        text[tlen] = '\0';
        printf("<%s> %s\n", hdr.sender_name, text);
        break;
    }

    default:
        printf("[!] Unknown message type: %u\n", hdr.msg_type);
        break;
    }

    fflush(stdout);
}

int main(int argc, char *argv[])
{
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <nickname> [server_ip] [port]\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *nickname = argv[1];
    const char *server_ip = DEFAULT_SERVER;
    int port = CHAT_PORT;

    if (strlen(nickname) >= MAX_NAME_LEN) {
        fprintf(stderr, "Nickname too long (max %d characters)\n", MAX_NAME_LEN - 1);
        return EXIT_FAILURE;
    }

    if (argc > 2)
        server_ip = argv[2];
    if (argc > 3) {
        port = atoi(argv[3]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[3]);
            return EXIT_FAILURE;
        }
    }

    /* Signal handling */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* Create UDP socket */
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port   = htons((uint16_t)port);
    if (inet_pton(AF_INET, server_ip, &serv_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid server address: %s\n", server_ip);
        close(sockfd);
        return EXIT_FAILURE;
    }

    printf("=== UDP Chat Client ===\n");
    printf("Nickname: %s\n", nickname);
    printf("Server:   %s:%d\n", server_ip, port);
    printf("Type messages and press Enter. Type 'quit' or Ctrl+D to leave.\n\n");

    /* Send JOIN message */
    if (send_join(sockfd, &serv_addr, nickname) < 0) {
        fprintf(stderr, "Failed to send JOIN\n");
        close(sockfd);
        return EXIT_FAILURE;
    }
    printf("*** Joined chat as \"%s\"\n", nickname);

    /* Main event loop using select() */
    char input_buf[INPUT_BUF_SIZE];
    uint8_t recv_buf[MAX_PACKET_SIZE];

    while (g_running) {
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(STDIN_FILENO, &readfds);
        FD_SET(sockfd, &readfds);

        int maxfd = sockfd > STDIN_FILENO ? sockfd : STDIN_FILENO;

        /* Use a timeout so we can check g_running periodically */
        struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };

        int ready = select(maxfd + 1, &readfds, NULL, NULL, &tv);
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            perror("select");
            break;
        }

        if (ready == 0)
            continue;  /* Timeout, loop back to check g_running */

        /* Check for incoming data from the server */
        if (FD_ISSET(sockfd, &readfds)) {
            ssize_t n = recvfrom(sockfd, recv_buf, sizeof(recv_buf), 0, NULL, NULL);
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                perror("recvfrom");
                break;
            }

            handle_server_message(recv_buf, (int)n);
        }

        /* Check for user input from stdin */
        if (FD_ISSET(STDIN_FILENO, &readfds)) {
            if (fgets(input_buf, sizeof(input_buf), stdin) == NULL) {
                /* EOF (Ctrl+D) */
                printf("\n");
                break;
            }

            /* Remove trailing newline */
            size_t len = strlen(input_buf);
            while (len > 0 && (input_buf[len - 1] == '\n' ||
                               input_buf[len - 1] == '\r')) {
                input_buf[--len] = '\0';
            }

            /* Skip empty lines */
            if (len == 0)
                continue;

            /* Check for quit command */
            if (strcmp(input_buf, "quit") == 0 ||
                strcmp(input_buf, "exit") == 0) {
                break;
            }

            /* Send the chat message */
            if (send_chat(sockfd, &serv_addr, nickname, input_buf) < 0) {
                fprintf(stderr, "Failed to send message\n");
            }
        }
    }

    /* Send LEAVE message before exiting */
    printf("*** Leaving chat...\n");
    send_leave(sockfd, &serv_addr, nickname);

    close(sockfd);
    printf("Goodbye!\n");

    return EXIT_SUCCESS;
}
