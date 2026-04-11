/*
 * 06_chat_client.c - Chat client for the thread pool chat server
 *
 * Features:
 *   - Connects to the chat server and sends a nickname
 *   - Uses a dedicated reader thread to receive messages from the server
 *   - Main thread reads from stdin and sends to the server
 *   - Displays messages with sender names
 *   - Supports /msg <nick> <text> for private messages
 *   - Clean exit on EOF (Ctrl+D) or server disconnect
 *
 * Usage: ./06_chat_client [server_ip] [port]
 * Defaults: 127.0.0.1 9001
 *
 * Compile: gcc -Wall -Wextra -g -o 06_chat_client 06_chat_client.c -lpthread
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <errno.h>

#define DEFAULT_HOST  "127.0.0.1"
#define DEFAULT_PORT  9001
#define BUFFER_SIZE   1024

/* Shared state between main thread and reader thread */
static volatile int g_connected = 1;

/*
 * Reader thread: continuously reads from the server socket and prints to stdout.
 * Exits when the server disconnects or on error.
 */
void *reader_thread(void *arg)
{
    int sockfd = *(int *)arg;
    char buf[BUFFER_SIZE];

    while (g_connected) {
        ssize_t nread = read(sockfd, buf, sizeof(buf) - 1);
        if (nread <= 0) {
            if (nread == 0) {
                printf("\n[Client] Server disconnected.\n");
            } else if (errno != EINTR) {
                perror("\n[Client] read");
            }
            g_connected = 0;
            break;
        }
        buf[nread] = '\0';

        /* Print server message directly (already formatted by server) */
        printf("%s", buf);
        fflush(stdout);
    }

    return NULL;
}

int main(int argc, char *argv[])
{
    const char *host = DEFAULT_HOST;
    int port = DEFAULT_PORT;

    if (argc > 1) {
        host = argv[1];
    }
    if (argc > 2) {
        port = atoi(argv[2]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[2]);
            return EXIT_FAILURE;
        }
    }

    /* Create socket and connect */
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    struct sockaddr_in serv_addr = {
        .sin_family = AF_INET,
        .sin_port = htons((uint16_t)port),
    };

    if (inet_pton(AF_INET, host, &serv_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid address: %s\n", host);
        close(sockfd);
        return EXIT_FAILURE;
    }

    printf("[Client] Connecting to %s:%d...\n", host, port);

    if (connect(sockfd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("connect");
        close(sockfd);
        return EXIT_FAILURE;
    }

    printf("[Client] Connected! Waiting for server prompt...\n");

    /* Read the nickname prompt from server */
    char buf[BUFFER_SIZE];
    ssize_t nread = read(sockfd, buf, sizeof(buf) - 1);
    if (nread <= 0) {
        fprintf(stderr, "[Client] Failed to read server prompt.\n");
        close(sockfd);
        return EXIT_FAILURE;
    }
    buf[nread] = '\0';
    printf("%s", buf);
    fflush(stdout);

    /* Read nickname from stdin and send to server */
    if (fgets(buf, sizeof(buf), stdin) == NULL) {
        fprintf(stderr, "[Client] No nickname provided.\n");
        close(sockfd);
        return EXIT_FAILURE;
    }

    /* Send nickname (including newline, server expects it) */
    if (write(sockfd, buf, strlen(buf)) < 0) {
        perror("write");
        close(sockfd);
        return EXIT_FAILURE;
    }

    /* Start reader thread to handle incoming messages */
    pthread_t reader_tid;
    int ret = pthread_create(&reader_tid, NULL, reader_thread, &sockfd);
    if (ret != 0) {
        fprintf(stderr, "pthread_create: %s\n", strerror(ret));
        close(sockfd);
        return EXIT_FAILURE;
    }

    /* Detach reader thread - it will exit when connection closes */
    pthread_detach(reader_tid);

    /* Main loop: read from stdin, send to server */
    while (g_connected) {
        if (fgets(buf, sizeof(buf), stdin) == NULL) {
            /* EOF (Ctrl+D) */
            printf("[Client] Disconnecting...\n");
            break;
        }

        /* Skip empty lines */
        if (buf[0] == '\n') {
            continue;
        }

        /* Send the message */
        ssize_t nwritten = write(sockfd, buf, strlen(buf));
        if (nwritten < 0) {
            if (errno == EPIPE) {
                printf("[Client] Server closed connection.\n");
            } else {
                perror("write");
            }
            break;
        }
    }

    /* Cleanup */
    g_connected = 0;
    close(sockfd);

    printf("[Client] Bye.\n");
    return 0;
}
