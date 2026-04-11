/*
 * 04_epoll_et_echo_server.c - High concurrency ET echo server (main project)
 *
 * Features:
 *   - Non-blocking sockets throughout
 *   - ET mode with proper read/write loops (drain until EAGAIN)
 *   - Per-connection write buffer (handles partial writes, registers EPOLLOUT)
 *   - EPOLLRDHUP handling for clean disconnect detection
 *   - Statistics: connections accepted, active connections, bytes transferred
 *   - Graceful shutdown on SIGINT
 *
 * Usage: ./04_epoll_et_echo_server [port]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>

#define DEFAULT_PORT        9004
#define MAX_EVENTS          1024
#define READ_BUF_SIZE       4096
#define WRITE_BUF_INIT_SIZE 4096
#define MAX_CONNECTIONS     10000

/* ---- Per-connection context ---- */
typedef struct {
    int      fd;
    char    *wbuf;          /* Write buffer for pending data */
    size_t   wbuf_size;     /* Allocated size of write buffer */
    size_t   wbuf_len;      /* Current data length in write buffer */
    int      active;        /* Whether this connection is active */
} conn_t;

/* ---- Global state ---- */
static volatile sig_atomic_t g_running = 1;
static int g_epfd = -1;

/* Statistics */
static unsigned long g_total_accepted  = 0;
static unsigned long g_active_conns    = 0;
static unsigned long g_bytes_received  = 0;
static unsigned long g_bytes_sent      = 0;

/* Connection table indexed by fd */
static conn_t *g_conns[MAX_CONNECTIONS];

/* ---- Signal handler ---- */
static void sigint_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

/* ---- Utility functions ---- */
static int set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

/* ---- Connection management ---- */
static conn_t *conn_create(int fd)
{
    if (fd < 0 || fd >= MAX_CONNECTIONS) {
        fprintf(stderr, "fd=%d exceeds MAX_CONNECTIONS=%d\n", fd, MAX_CONNECTIONS);
        return NULL;
    }

    conn_t *conn = calloc(1, sizeof(conn_t));
    if (!conn) {
        perror("calloc conn");
        return NULL;
    }

    conn->fd        = fd;
    conn->wbuf      = NULL;
    conn->wbuf_size = 0;
    conn->wbuf_len  = 0;
    conn->active    = 1;

    g_conns[fd] = conn;
    return conn;
}

static void conn_destroy(conn_t *conn)
{
    if (!conn) return;

    if (conn->fd >= 0 && conn->fd < MAX_CONNECTIONS) {
        g_conns[conn->fd] = NULL;
    }

    epoll_ctl(g_epfd, EPOLL_CTL_DEL, conn->fd, NULL);
    close(conn->fd);
    free(conn->wbuf);
    free(conn);

    g_active_conns--;
}

static conn_t *conn_get(int fd)
{
    if (fd < 0 || fd >= MAX_CONNECTIONS) return NULL;
    return g_conns[fd];
}

/* Append data to the connection's write buffer */
static int conn_append_write(conn_t *conn, const char *data, size_t len)
{
    size_t needed = conn->wbuf_len + len;

    if (needed > conn->wbuf_size) {
        /* Grow the write buffer */
        size_t new_size = conn->wbuf_size ? conn->wbuf_size : WRITE_BUF_INIT_SIZE;
        while (new_size < needed) {
            new_size *= 2;
        }
        char *new_buf = realloc(conn->wbuf, new_size);
        if (!new_buf) {
            perror("realloc wbuf");
            return -1;
        }
        conn->wbuf      = new_buf;
        conn->wbuf_size = new_size;
    }

    memcpy(conn->wbuf + conn->wbuf_len, data, len);
    conn->wbuf_len += len;
    return 0;
}

/* Attempt to flush the write buffer. Returns 0 on success, -1 on error. */
static int conn_flush_write(conn_t *conn)
{
    while (conn->wbuf_len > 0) {
        ssize_t n = write(conn->fd, conn->wbuf, conn->wbuf_len);
        if (n > 0) {
            g_bytes_sent += n;
            /* Remove sent bytes by shifting buffer */
            conn->wbuf_len -= n;
            if (conn->wbuf_len > 0) {
                memmove(conn->wbuf, conn->wbuf + n, conn->wbuf_len);
            }
        } else if (n == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                /* Send buffer full, register EPOLLOUT to continue later */
                struct epoll_event ev;
                ev.events  = EPOLLIN | EPOLLOUT | EPOLLET | EPOLLRDHUP;
                ev.data.fd = conn->fd;
                if (epoll_ctl(g_epfd, EPOLL_CTL_MOD, conn->fd, &ev) < 0) {
                    perror("epoll_ctl MOD +EPOLLOUT");
                    return -1;
                }
                return 0;  /* Will continue in EPOLLOUT handler */
            }
            if (errno == EINTR) {
                continue;
            }
            perror("write");
            return -1;
        }
    }

    /* All data sent; remove EPOLLOUT if it was set */
    struct epoll_event ev;
    ev.events  = EPOLLIN | EPOLLET | EPOLLRDHUP;
    ev.data.fd = conn->fd;
    if (epoll_ctl(g_epfd, EPOLL_CTL_MOD, conn->fd, &ev) < 0) {
        perror("epoll_ctl MOD -EPOLLOUT");
        return -1;
    }

    return 0;
}

/* ---- Socket creation ---- */
static int create_listen_socket(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { perror("socket"); exit(EXIT_FAILURE); }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));

    struct sockaddr_in addr = {0};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind"); close(fd); exit(EXIT_FAILURE);
    }
    if (listen(fd, 1024) < 0) {
        perror("listen"); close(fd); exit(EXIT_FAILURE);
    }

    set_nonblocking(fd);
    return fd;
}

/* ---- Event handlers ---- */

static void handle_accept(int listenfd)
{
    /* ET mode: accept all pending connections */
    while (1) {
        struct sockaddr_in client_addr;
        socklen_t addrlen = sizeof(client_addr);
        int connfd = accept(listenfd, (struct sockaddr *)&client_addr, &addrlen);
        if (connfd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            perror("accept");
            break;
        }

        if (connfd >= MAX_CONNECTIONS) {
            fprintf(stderr, "Too many connections (fd=%d >= %d), rejecting\n",
                    connfd, MAX_CONNECTIONS);
            close(connfd);
            continue;
        }

        set_nonblocking(connfd);

        /* Disable Nagle's algorithm for lower latency */
        int opt = 1;
        setsockopt(connfd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));

        conn_t *conn = conn_create(connfd);
        if (!conn) {
            close(connfd);
            continue;
        }

        struct epoll_event ev;
        ev.events  = EPOLLIN | EPOLLET | EPOLLRDHUP;
        ev.data.fd = connfd;
        if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, connfd, &ev) < 0) {
            perror("epoll_ctl ADD connfd");
            conn_destroy(conn);
            continue;
        }

        g_total_accepted++;
        g_active_conns++;
    }
}

static void handle_read(conn_t *conn)
{
    char buf[READ_BUF_SIZE];

    /* ET mode: drain receive buffer until EAGAIN */
    while (1) {
        ssize_t n = read(conn->fd, buf, sizeof(buf));
        if (n > 0) {
            g_bytes_received += n;

            /* Echo: append to write buffer */
            if (conn_append_write(conn, buf, n) < 0) {
                conn_destroy(conn);
                return;
            }
        } else if (n == 0) {
            /* Peer closed */
            conn_destroy(conn);
            return;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;  /* All data read */
            }
            if (errno == EINTR) {
                continue;
            }
            perror("read");
            conn_destroy(conn);
            return;
        }
    }

    /* Try to flush accumulated write data */
    if (conn->wbuf_len > 0) {
        if (conn_flush_write(conn) < 0) {
            conn_destroy(conn);
        }
    }
}

static void handle_write(conn_t *conn)
{
    /* EPOLLOUT fired: try to flush pending write buffer */
    if (conn->wbuf_len > 0) {
        if (conn_flush_write(conn) < 0) {
            conn_destroy(conn);
        }
    }
}

static void print_stats(void)
{
    printf("\n--- Server Statistics ---\n");
    printf("  Total connections accepted: %lu\n", g_total_accepted);
    printf("  Active connections:         %lu\n", g_active_conns);
    printf("  Bytes received:             %lu\n", g_bytes_received);
    printf("  Bytes sent:                 %lu\n", g_bytes_sent);
    printf("------------------------\n\n");
}

/* ---- Main ---- */
int main(int argc, char *argv[])
{
    int port = (argc > 1) ? atoi(argv[1]) : DEFAULT_PORT;

    /* Install signal handler for graceful shutdown */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigint_handler;
    sigaction(SIGINT, &sa, NULL);

    /* Initialize connection table */
    memset(g_conns, 0, sizeof(g_conns));

    int listenfd = create_listen_socket(port);

    g_epfd = epoll_create1(EPOLL_CLOEXEC);
    if (g_epfd < 0) {
        perror("epoll_create1");
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    struct epoll_event ev;
    ev.events  = EPOLLIN | EPOLLET;
    ev.data.fd = listenfd;
    if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, listenfd, &ev) < 0) {
        perror("epoll_ctl listenfd");
        close(g_epfd);
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    printf("[ET Echo Server] Listening on port %d (max %d connections)\n",
           port, MAX_CONNECTIONS);
    printf("[ET Echo Server] Press Ctrl+C for graceful shutdown\n");

    struct epoll_event events[MAX_EVENTS];
    time_t last_stats = time(NULL);

    while (g_running) {
        int nready = epoll_wait(g_epfd, events, MAX_EVENTS, 1000);
        if (nready < 0) {
            if (errno == EINTR)
                continue;
            perror("epoll_wait");
            break;
        }

        for (int i = 0; i < nready; i++) {
            int fd = events[i].data.fd;
            uint32_t emask = events[i].events;

            if (fd == listenfd) {
                handle_accept(listenfd);
                continue;
            }

            conn_t *conn = conn_get(fd);
            if (!conn) continue;

            /* Handle error */
            if (emask & EPOLLERR) {
                int err = 0;
                socklen_t errlen = sizeof(err);
                getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &errlen);
                fprintf(stderr, "[ET Echo Server] Error on fd=%d: %s\n",
                        fd, strerror(err));
                conn_destroy(conn);
                continue;
            }

            /* Handle peer disconnect */
            if (emask & EPOLLRDHUP) {
                conn_destroy(conn);
                continue;
            }

            /* Handle hangup (without readable data) */
            if ((emask & EPOLLHUP) && !(emask & EPOLLIN)) {
                conn_destroy(conn);
                continue;
            }

            /* Handle readable */
            if (emask & EPOLLIN) {
                handle_read(conn);
                /* conn may have been destroyed in handle_read */
                conn = conn_get(fd);
                if (!conn) continue;
            }

            /* Handle writable (pending write buffer) */
            if (emask & EPOLLOUT) {
                handle_write(conn);
            }
        }

        /* Print stats every 10 seconds */
        time_t now = time(NULL);
        if (now - last_stats >= 10) {
            print_stats();
            last_stats = now;
        }
    }

    /* Graceful shutdown */
    printf("\n[ET Echo Server] Shutting down...\n");
    print_stats();

    /* Close all active connections */
    for (int i = 0; i < MAX_CONNECTIONS; i++) {
        if (g_conns[i]) {
            conn_destroy(g_conns[i]);
        }
    }

    close(g_epfd);
    close(listenfd);

    printf("[ET Echo Server] Goodbye.\n");
    return 0;
}
