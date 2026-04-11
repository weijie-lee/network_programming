/*
 * 03_select_echo_server.c - Single-threaded echo server using select()
 *
 * Demonstrates I/O multiplexing with select():
 *   - Monitors a listening socket and all connected clients
 *   - Accepts new connections when the listening socket is readable
 *   - Reads and echoes data when a client socket is readable
 *   - Properly tracks max_fd and manages fd_set
 *   - Handles FD_SETSIZE limit gracefully
 *
 * Usage: ./03_select_echo_server [port]
 *        Default port: 9000
 *
 * Test:  telnet 127.0.0.1 9000
 *        (or use multiple terminals for concurrent clients)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <netinet/in.h>

#define DEFAULT_PORT  9000
#define BUF_SIZE      1024

static volatile sig_atomic_t g_running = 1;

static void sigint_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

/* Create, bind, and listen on a TCP socket */
static int create_listen_socket(int port)
{
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd == -1) {
        perror("socket");
        return -1;
    }

    /* Allow address reuse to avoid "Address already in use" */
    int opt = 1;
    if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
        perror("setsockopt SO_REUSEADDR");
        close(listen_fd);
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);

    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror("bind");
        close(listen_fd);
        return -1;
    }

    if (listen(listen_fd, 128) == -1) {
        perror("listen");
        close(listen_fd);
        return -1;
    }

    return listen_fd;
}

int main(int argc, char *argv[])
{
    int port = DEFAULT_PORT;
    if (argc > 1) {
        port = atoi(argv[1]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[1]);
            return EXIT_FAILURE;
        }
    }

    /* Install signal handler for graceful shutdown */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigint_handler;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* Ignore SIGPIPE so writes to broken pipes return EPIPE instead */
    signal(SIGPIPE, SIG_IGN);

    int listen_fd = create_listen_socket(port);
    if (listen_fd == -1) {
        return EXIT_FAILURE;
    }

    printf("[SERVER] Select-based echo server listening on port %d\n", port);
    printf("[SERVER] FD_SETSIZE = %d (max fds select can monitor)\n", FD_SETSIZE);
    printf("[SERVER] Press Ctrl+C to stop.\n\n");

    /*
     * Master fd_set: maintains the set of all fds we want to monitor.
     * We copy this into a temporary set before each select() call because
     * select() modifies the passed fd_set.
     */
    fd_set master_set;
    FD_ZERO(&master_set);
    FD_SET(listen_fd, &master_set);

    int max_fd = listen_fd;
    int client_count = 0;

    while (g_running) {
        /* Copy master set - select will modify read_set */
        fd_set read_set = master_set;

        /* Use a timeout so we can check g_running periodically */
        struct timeval tv;
        tv.tv_sec = 1;
        tv.tv_usec = 0;

        int ready = select(max_fd + 1, &read_set, NULL, NULL, &tv);

        if (ready == -1) {
            if (errno == EINTR) {
                continue;   /* Interrupted by signal, check g_running */
            }
            perror("select");
            break;
        }

        if (ready == 0) {
            continue;   /* Timeout, loop back */
        }

        /*
         * Iterate through all possible fds to find which are ready.
         * This is the O(n) scan - one of select's weaknesses.
         */
        for (int fd = 0; fd <= max_fd && ready > 0; fd++) {
            if (!FD_ISSET(fd, &read_set)) {
                continue;
            }
            ready--;

            if (fd == listen_fd) {
                /* === Listening socket is readable: new connection === */
                struct sockaddr_in client_addr;
                socklen_t addr_len = sizeof(client_addr);
                int client_fd = accept(listen_fd,
                                       (struct sockaddr *)&client_addr,
                                       &addr_len);

                if (client_fd == -1) {
                    if (errno == EINTR) continue;
                    perror("accept");
                    continue;
                }

                /* Check FD_SETSIZE limit before adding */
                if (client_fd >= FD_SETSIZE) {
                    fprintf(stderr,
                            "[SERVER] Client fd %d >= FD_SETSIZE (%d), "
                            "rejecting connection.\n",
                            client_fd, FD_SETSIZE);
                    close(client_fd);
                    continue;
                }

                /* Add the new client to the master set */
                FD_SET(client_fd, &master_set);
                if (client_fd > max_fd) {
                    max_fd = client_fd;
                }
                client_count++;

                char client_ip[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &client_addr.sin_addr,
                          client_ip, sizeof(client_ip));

                printf("[SERVER] New client fd=%d from %s:%d "
                       "(total clients: %d)\n",
                       client_fd, client_ip,
                       ntohs(client_addr.sin_port), client_count);

            } else {
                /* === Client socket is readable: data or disconnect === */
                char buf[BUF_SIZE];
                ssize_t n = read(fd, buf, sizeof(buf));

                if (n <= 0) {
                    /* n == 0: client disconnected cleanly */
                    /* n == -1: read error */
                    if (n == -1) {
                        perror("read");
                    }

                    printf("[SERVER] Client fd=%d disconnected "
                           "(total clients: %d)\n",
                           fd, client_count - 1);

                    close(fd);
                    FD_CLR(fd, &master_set);
                    client_count--;

                    /* Recalculate max_fd if we removed the highest one */
                    if (fd == max_fd) {
                        while (max_fd > listen_fd &&
                               !FD_ISSET(max_fd, &master_set)) {
                            max_fd--;
                        }
                    }
                } else {
                    /* Echo data back to the client */
                    ssize_t total_written = 0;
                    while (total_written < n) {
                        ssize_t w = write(fd, buf + total_written,
                                          (size_t)(n - total_written));
                        if (w == -1) {
                            if (errno == EINTR) continue;
                            perror("write");
                            break;
                        }
                        total_written += w;
                    }
                }
            }
        }
    }

    /* Cleanup: close all connected clients */
    printf("\n[SERVER] Shutting down...\n");
    for (int fd = 0; fd <= max_fd; fd++) {
        if (FD_ISSET(fd, &master_set)) {
            close(fd);
        }
    }

    printf("[SERVER] Server stopped.\n");
    return 0;
}
