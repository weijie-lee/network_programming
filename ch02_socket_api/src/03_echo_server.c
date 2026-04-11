/*
 * 03_echo_server.c - TCP Echo Server (single client at a time)
 *
 * Compile: gcc -Wall -Wextra -g -o 03_echo_server 03_echo_server.c
 * Run:     ./03_echo_server [port]
 *          Default port: 9000
 *
 * The server accepts one client, echoes everything back, and when
 * the client disconnects, waits for the next client.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define DEFAULT_PORT 9000
#define BUF_SIZE     4096

static volatile sig_atomic_t g_running = 1;

static void sigint_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

/*
 * Handle one connected client: read data, echo it back.
 * Returns when the client disconnects or an error occurs.
 */
static void handle_client(int connfd, const struct sockaddr_in *client_addr)
{
    char client_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &client_addr->sin_addr, client_ip, sizeof(client_ip));
    printf("Client connected: %s:%d (fd=%d)\n",
           client_ip, ntohs(client_addr->sin_port), connfd);

    char buf[BUF_SIZE];
    ssize_t nread;

    while ((nread = recv(connfd, buf, sizeof(buf), 0)) > 0) {
        /* Echo back the received data, handling partial writes */
        const char *ptr = buf;
        ssize_t remaining = nread;

        while (remaining > 0) {
            ssize_t nwritten = send(connfd, ptr, remaining, MSG_NOSIGNAL);
            if (nwritten < 0) {
                if (errno == EINTR)
                    continue;
                perror("send");
                goto done;
            }
            ptr += nwritten;
            remaining -= nwritten;
        }
    }

    if (nread < 0) {
        if (errno != EINTR)
            perror("recv");
    } else {
        /* nread == 0: client closed the connection */
        printf("Client %s:%d disconnected\n",
               client_ip, ntohs(client_addr->sin_port));
    }

done:
    close(connfd);
}

int main(int argc, char *argv[])
{
    int port = DEFAULT_PORT;
    if (argc > 1)
        port = atoi(argv[1]);

    /* Install SIGINT handler for clean shutdown */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigint_handler;
    sigaction(SIGINT, &sa, NULL);

    /* Ignore SIGPIPE so we get EPIPE from send() instead */
    signal(SIGPIPE, SIG_IGN);

    /* Step 1: Create TCP socket */
    int listenfd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenfd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    /* Allow port reuse to avoid EADDRINUSE on restart */
    int optval = 1;
    if (setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR,
                   &optval, sizeof(optval)) < 0) {
        perror("setsockopt(SO_REUSEADDR)");
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    /* Step 2: Bind to all interfaces on the specified port */
    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family      = AF_INET;
    serv_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    serv_addr.sin_port        = htons(port);

    if (bind(listenfd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("bind");
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    /* Step 3: Listen with a reasonable backlog */
    if (listen(listenfd, 5) < 0) {
        perror("listen");
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    printf("Echo server listening on port %d (fd=%d)\n", port, listenfd);
    printf("Press Ctrl+C to stop.\n");

    /* Step 4: Accept loop - one client at a time */
    while (g_running) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);

        int connfd = accept(listenfd, (struct sockaddr *)&client_addr,
                            &client_len);
        if (connfd < 0) {
            if (errno == EINTR)
                continue;  /* interrupted by signal, check g_running */
            perror("accept");
            continue;
        }

        handle_client(connfd, &client_addr);
    }

    printf("\nShutting down server.\n");
    close(listenfd);
    return 0;
}
