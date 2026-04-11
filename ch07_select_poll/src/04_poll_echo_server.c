/*
 * 04_poll_echo_server.c - Single-threaded echo server using poll()
 *
 * Same functionality as the select version, but using poll():
 *   - Uses a dynamic pollfd array instead of fd_set
 *   - No FD_SETSIZE limit
 *   - Cleaner separation of requested events (events) and results (revents)
 *   - No need to rebuild the set each iteration
 *
 * Usage: ./04_poll_echo_server [port]
 *        Default port: 9001
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <netinet/in.h>

#define DEFAULT_PORT     9001
#define BUF_SIZE         1024
#define INITIAL_CAPACITY 16

static volatile sig_atomic_t g_running = 1;

static void sigint_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

/* Dynamic array of pollfd entries */
struct pollfd_array {
    struct pollfd *fds;
    int count;       /* Number of active entries */
    int capacity;    /* Allocated capacity */
};

/* Initialize the pollfd array with a given initial capacity */
static int pollfd_array_init(struct pollfd_array *pa, int capacity)
{
    pa->fds = malloc(sizeof(struct pollfd) * (size_t)capacity);
    if (!pa->fds) {
        perror("malloc");
        return -1;
    }
    pa->count = 0;
    pa->capacity = capacity;
    return 0;
}

/* Add a new fd to the pollfd array, growing if necessary */
static int pollfd_array_add(struct pollfd_array *pa, int fd, short events)
{
    if (pa->count >= pa->capacity) {
        int new_cap = pa->capacity * 2;
        struct pollfd *new_fds = realloc(pa->fds,
                                         sizeof(struct pollfd) * (size_t)new_cap);
        if (!new_fds) {
            perror("realloc");
            return -1;
        }
        pa->fds = new_fds;
        pa->capacity = new_cap;
        printf("[SERVER] pollfd array grown to capacity %d\n", new_cap);
    }

    pa->fds[pa->count].fd = fd;
    pa->fds[pa->count].events = events;
    pa->fds[pa->count].revents = 0;
    pa->count++;
    return 0;
}

/* Remove an fd at a given index by swapping with the last entry */
static void pollfd_array_remove(struct pollfd_array *pa, int index)
{
    if (index < 0 || index >= pa->count) return;

    /* Swap with the last element for O(1) removal */
    pa->count--;
    if (index != pa->count) {
        pa->fds[index] = pa->fds[pa->count];
    }
}

/* Free the pollfd array */
static void pollfd_array_free(struct pollfd_array *pa)
{
    free(pa->fds);
    pa->fds = NULL;
    pa->count = 0;
    pa->capacity = 0;
}

/* Create, bind, and listen on a TCP socket */
static int create_listen_socket(int port)
{
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd == -1) {
        perror("socket");
        return -1;
    }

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

    /* Install signal handlers */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigint_handler;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    int listen_fd = create_listen_socket(port);
    if (listen_fd == -1) {
        return EXIT_FAILURE;
    }

    printf("[SERVER] Poll-based echo server listening on port %d\n", port);
    printf("[SERVER] No FD_SETSIZE limit with poll!\n");
    printf("[SERVER] Press Ctrl+C to stop.\n\n");

    /* Initialize pollfd dynamic array */
    struct pollfd_array pa;
    if (pollfd_array_init(&pa, INITIAL_CAPACITY) == -1) {
        close(listen_fd);
        return EXIT_FAILURE;
    }

    /* The first entry is always the listening socket */
    pollfd_array_add(&pa, listen_fd, POLLIN);

    int client_count = 0;

    while (g_running) {
        /* poll() timeout in milliseconds; 1000ms = 1s */
        int ready = poll(pa.fds, (nfds_t)pa.count, 1000);

        if (ready == -1) {
            if (errno == EINTR) continue;
            perror("poll");
            break;
        }

        if (ready == 0) {
            continue;   /* Timeout */
        }

        /*
         * Iterate through the pollfd array.
         * Note: we iterate in reverse when removing to avoid
         * re-checking swapped elements (swap-remove from the end).
         * However, for clarity here, we iterate forward and
         * handle removal carefully.
         */
        int count = pa.count;   /* Snapshot: new clients added within loop */
        for (int i = 0; i < count && ready > 0; i++) {
            if (pa.fds[i].revents == 0) {
                continue;
            }
            ready--;

            if (pa.fds[i].fd == listen_fd) {
                /* === Listening socket: accept new connections === */
                if (pa.fds[i].revents & POLLIN) {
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

                    if (pollfd_array_add(&pa, client_fd, POLLIN) == -1) {
                        fprintf(stderr,
                                "[SERVER] Failed to add client, closing.\n");
                        close(client_fd);
                        continue;
                    }

                    client_count++;

                    char client_ip[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, &client_addr.sin_addr,
                              client_ip, sizeof(client_ip));

                    printf("[SERVER] New client fd=%d from %s:%d "
                           "(total clients: %d)\n",
                           client_fd, client_ip,
                           ntohs(client_addr.sin_port), client_count);
                }
            } else {
                /* === Client socket: handle data or errors === */
                int fd = pa.fds[i].fd;

                if (pa.fds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                    /* Error or hangup on this socket */
                    printf("[SERVER] Client fd=%d error/hangup "
                           "(revents=0x%x), closing.\n",
                           fd, pa.fds[i].revents);
                    close(fd);
                    pollfd_array_remove(&pa, i);
                    client_count--;
                    count--;
                    i--;    /* Re-check this index (swapped element) */
                    printf("[SERVER] Clients remaining: %d\n", client_count);
                    continue;
                }

                if (pa.fds[i].revents & POLLIN) {
                    char buf[BUF_SIZE];
                    ssize_t n = read(fd, buf, sizeof(buf));

                    if (n <= 0) {
                        if (n == -1) {
                            perror("read");
                        }
                        printf("[SERVER] Client fd=%d disconnected "
                               "(total clients: %d)\n",
                               fd, client_count - 1);
                        close(fd);
                        pollfd_array_remove(&pa, i);
                        client_count--;
                        count--;
                        i--;
                    } else {
                        /* Echo data back */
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
    }

    /* Cleanup: close all fds */
    printf("\n[SERVER] Shutting down...\n");
    for (int i = 0; i < pa.count; i++) {
        if (pa.fds[i].fd >= 0) {
            close(pa.fds[i].fd);
        }
    }
    pollfd_array_free(&pa);

    printf("[SERVER] Server stopped.\n");
    return 0;
}
