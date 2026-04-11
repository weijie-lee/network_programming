/*
 * 06_stress_test.c - Pressure test for epoll echo servers
 *
 * Creates many concurrent connections using epoll on the client side.
 * Each connection sends a message, waits for echo, and verifies correctness.
 *
 * Measures: total time, connections/sec, messages/sec, throughput
 *
 * Usage: ./06_stress_test <server_ip> <port> [num_connections] [messages_per_conn]
 *   Defaults: 1000 connections, 10 messages per connection
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>

#define MAX_EVENTS      256
#define MSG_SIZE        64
#define BUF_SIZE        256

/* State machine for each connection */
typedef enum {
    STATE_CONNECTING,
    STATE_SENDING,
    STATE_RECEIVING,
    STATE_DONE,
    STATE_ERROR
} conn_state_t;

typedef struct {
    int           fd;
    conn_state_t  state;
    int           msgs_sent;
    int           msgs_recv;
    int           msgs_target;
    char          send_buf[MSG_SIZE];
    int           send_len;
    int           send_offset;
    char          recv_buf[BUF_SIZE];
    int           recv_len;
    int           recv_expected;
    int           verified_ok;
} stress_conn_t;

/* Global state */
static int              g_epfd;
static struct sockaddr_in g_server_addr;
static int              g_num_conns;
static int              g_msgs_per_conn;
static stress_conn_t   *g_conns;
static int              g_active = 0;
static int              g_completed = 0;
static int              g_errors = 0;
static long             g_total_msgs_sent = 0;
static long             g_total_msgs_recv = 0;
static long             g_total_bytes_sent = 0;
static long             g_total_bytes_recv = 0;
static int              g_verify_failures = 0;

static int set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static double timespec_diff(struct timespec *start, struct timespec *end)
{
    return (end->tv_sec - start->tv_sec) + (end->tv_nsec - start->tv_nsec) / 1e9;
}

/* Generate a test message for connection i, message number m */
static void make_message(stress_conn_t *conn, int conn_id)
{
    snprintf(conn->send_buf, MSG_SIZE, "C%04d-M%04d-ECHO-TEST\n",
             conn_id, conn->msgs_sent);
    conn->send_len    = strlen(conn->send_buf);
    conn->send_offset = 0;
}

/* Start a new connection */
static int start_connection(int idx)
{
    stress_conn_t *conn = &g_conns[idx];
    memset(conn, 0, sizeof(*conn));

    conn->fd = socket(AF_INET, SOCK_STREAM, 0);
    if (conn->fd < 0) {
        perror("socket");
        conn->state = STATE_ERROR;
        g_errors++;
        return -1;
    }

    set_nonblocking(conn->fd);

    int opt = 1;
    setsockopt(conn->fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));

    conn->msgs_target = g_msgs_per_conn;
    conn->state = STATE_CONNECTING;

    int ret = connect(conn->fd, (struct sockaddr *)&g_server_addr, sizeof(g_server_addr));
    if (ret == 0) {
        /* Connected immediately */
        conn->state = STATE_SENDING;
        make_message(conn, idx);

        struct epoll_event ev;
        ev.events  = EPOLLOUT | EPOLLET;
        ev.data.u32 = idx;
        epoll_ctl(g_epfd, EPOLL_CTL_ADD, conn->fd, &ev);
    } else if (errno == EINPROGRESS) {
        /* Connection in progress */
        struct epoll_event ev;
        ev.events  = EPOLLOUT | EPOLLET;
        ev.data.u32 = idx;
        epoll_ctl(g_epfd, EPOLL_CTL_ADD, conn->fd, &ev);
    } else {
        perror("connect");
        close(conn->fd);
        conn->fd = -1;
        conn->state = STATE_ERROR;
        g_errors++;
        return -1;
    }

    g_active++;
    return 0;
}

/* Handle writable event */
static void handle_writable(int idx)
{
    stress_conn_t *conn = &g_conns[idx];

    if (conn->state == STATE_CONNECTING) {
        /* Check if connect succeeded */
        int err = 0;
        socklen_t errlen = sizeof(err);
        getsockopt(conn->fd, SOL_SOCKET, SO_ERROR, &err, &errlen);
        if (err != 0) {
            fprintf(stderr, "Connection %d failed: %s\n", idx, strerror(err));
            epoll_ctl(g_epfd, EPOLL_CTL_DEL, conn->fd, NULL);
            close(conn->fd);
            conn->fd = -1;
            conn->state = STATE_ERROR;
            g_active--;
            g_errors++;
            return;
        }
        conn->state = STATE_SENDING;
        make_message(conn, idx);
    }

    if (conn->state == STATE_SENDING) {
        /* Send data loop */
        while (conn->send_offset < conn->send_len) {
            ssize_t n = write(conn->fd, conn->send_buf + conn->send_offset,
                              conn->send_len - conn->send_offset);
            if (n > 0) {
                conn->send_offset += n;
                g_total_bytes_sent += n;
            } else if (n == -1) {
                if (errno == EAGAIN || errno == EWOULDBLOCK)
                    return;  /* Will continue on next EPOLLOUT */
                if (errno == EINTR)
                    continue;
                /* Error */
                epoll_ctl(g_epfd, EPOLL_CTL_DEL, conn->fd, NULL);
                close(conn->fd);
                conn->fd = -1;
                conn->state = STATE_ERROR;
                g_active--;
                g_errors++;
                return;
            }
        }

        /* All data sent, switch to receiving */
        conn->msgs_sent++;
        g_total_msgs_sent++;
        conn->recv_len = 0;
        conn->recv_expected = conn->send_len;
        conn->state = STATE_RECEIVING;

        struct epoll_event ev;
        ev.events  = EPOLLIN | EPOLLET;
        ev.data.u32 = idx;
        epoll_ctl(g_epfd, EPOLL_CTL_MOD, conn->fd, &ev);
    }
}

/* Handle readable event */
static void handle_readable(int idx)
{
    stress_conn_t *conn = &g_conns[idx];

    if (conn->state != STATE_RECEIVING)
        return;

    /* Read loop until EAGAIN */
    while (conn->recv_len < conn->recv_expected) {
        ssize_t n = read(conn->fd, conn->recv_buf + conn->recv_len,
                         conn->recv_expected - conn->recv_len);
        if (n > 0) {
            conn->recv_len += n;
            g_total_bytes_recv += n;
        } else if (n == 0) {
            /* Server closed */
            epoll_ctl(g_epfd, EPOLL_CTL_DEL, conn->fd, NULL);
            close(conn->fd);
            conn->fd = -1;
            conn->state = STATE_ERROR;
            g_active--;
            g_errors++;
            return;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return;  /* Wait for more data */
            if (errno == EINTR)
                continue;
            epoll_ctl(g_epfd, EPOLL_CTL_DEL, conn->fd, NULL);
            close(conn->fd);
            conn->fd = -1;
            conn->state = STATE_ERROR;
            g_active--;
            g_errors++;
            return;
        }
    }

    /* Full echo received, verify */
    conn->msgs_recv++;
    g_total_msgs_recv++;

    if (memcmp(conn->send_buf, conn->recv_buf, conn->send_len) == 0) {
        conn->verified_ok++;
    } else {
        g_verify_failures++;
    }

    /* Check if we need to send more messages */
    if (conn->msgs_sent < conn->msgs_target) {
        conn->state = STATE_SENDING;
        make_message(conn, idx);

        struct epoll_event ev;
        ev.events  = EPOLLOUT | EPOLLET;
        ev.data.u32 = idx;
        epoll_ctl(g_epfd, EPOLL_CTL_MOD, conn->fd, &ev);
    } else {
        /* Done with this connection */
        epoll_ctl(g_epfd, EPOLL_CTL_DEL, conn->fd, NULL);
        close(conn->fd);
        conn->fd = -1;
        conn->state = STATE_DONE;
        g_active--;
        g_completed++;
    }
}

int main(int argc, char *argv[])
{
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <server_ip> <port> [num_connections] [messages_per_conn]\n",
                argv[0]);
        return EXIT_FAILURE;
    }

    const char *server_ip = argv[1];
    int port = atoi(argv[2]);
    g_num_conns     = (argc > 3) ? atoi(argv[3]) : 1000;
    g_msgs_per_conn = (argc > 4) ? atoi(argv[4]) : 10;

    printf("=== Stress Test Configuration ===\n");
    printf("  Server:              %s:%d\n", server_ip, port);
    printf("  Connections:         %d\n", g_num_conns);
    printf("  Messages/conn:       %d\n", g_msgs_per_conn);
    printf("  Total messages:      %d\n", g_num_conns * g_msgs_per_conn);
    printf("=================================\n\n");

    /* Setup server address */
    memset(&g_server_addr, 0, sizeof(g_server_addr));
    g_server_addr.sin_family = AF_INET;
    g_server_addr.sin_port   = htons(port);
    if (inet_pton(AF_INET, server_ip, &g_server_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid address: %s\n", server_ip);
        return EXIT_FAILURE;
    }

    /* Allocate connection array */
    g_conns = calloc(g_num_conns, sizeof(stress_conn_t));
    if (!g_conns) {
        perror("calloc");
        return EXIT_FAILURE;
    }

    /* Create epoll instance */
    g_epfd = epoll_create1(EPOLL_CLOEXEC);
    if (g_epfd < 0) {
        perror("epoll_create1");
        free(g_conns);
        return EXIT_FAILURE;
    }

    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);

    /* Start all connections */
    printf("Starting %d connections...\n", g_num_conns);
    for (int i = 0; i < g_num_conns; i++) {
        start_connection(i);
    }
    printf("All connection attempts initiated. Active: %d, Errors: %d\n\n",
           g_active, g_errors);

    /* Event loop */
    struct epoll_event events[MAX_EVENTS];
    int progress_interval = g_num_conns / 10;
    if (progress_interval < 1) progress_interval = 1;
    int last_progress = 0;

    while (g_active > 0) {
        int nready = epoll_wait(g_epfd, events, MAX_EVENTS, 5000);
        if (nready < 0) {
            if (errno == EINTR) continue;
            perror("epoll_wait");
            break;
        }

        if (nready == 0) {
            fprintf(stderr, "Timeout waiting for events (active=%d)\n", g_active);
            break;
        }

        for (int i = 0; i < nready; i++) {
            int idx = events[i].data.u32;
            uint32_t emask = events[i].events;

            if (emask & (EPOLLERR | EPOLLHUP)) {
                stress_conn_t *conn = &g_conns[idx];
                if (conn->fd >= 0) {
                    epoll_ctl(g_epfd, EPOLL_CTL_DEL, conn->fd, NULL);
                    close(conn->fd);
                    conn->fd = -1;
                    conn->state = STATE_ERROR;
                    g_active--;
                    g_errors++;
                }
                continue;
            }

            if (emask & EPOLLOUT) {
                handle_writable(idx);
            }
            if (emask & EPOLLIN) {
                handle_readable(idx);
            }
        }

        /* Progress reporting */
        if (g_completed - last_progress >= progress_interval) {
            printf("  Progress: %d/%d completed (%d errors)\n",
                   g_completed, g_num_conns, g_errors);
            last_progress = g_completed;
        }
    }

    clock_gettime(CLOCK_MONOTONIC, &end);
    double elapsed = timespec_diff(&start, &end);

    /* Print results */
    printf("\n=== Stress Test Results ===\n");
    printf("  Total time:          %.3f seconds\n", elapsed);
    printf("  Connections:         %d completed, %d errors\n", g_completed, g_errors);
    printf("  Messages sent:       %ld\n", g_total_msgs_sent);
    printf("  Messages received:   %ld\n", g_total_msgs_recv);
    printf("  Verify failures:     %d\n", g_verify_failures);
    printf("  Bytes sent:          %ld\n", g_total_bytes_sent);
    printf("  Bytes received:      %ld\n", g_total_bytes_recv);

    if (elapsed > 0) {
        printf("  Connections/sec:     %.1f\n", g_completed / elapsed);
        printf("  Messages/sec:        %.1f\n", g_total_msgs_recv / elapsed);
        printf("  Throughput:          %.2f MB/s\n",
               (g_total_bytes_sent + g_total_bytes_recv) / elapsed / (1024.0 * 1024.0));
    }

    printf("===========================\n");

    if (g_verify_failures == 0 && g_errors == 0) {
        printf("\nRESULT: ALL PASSED\n");
    } else {
        printf("\nRESULT: FAILURES DETECTED\n");
    }

    /* Cleanup */
    for (int i = 0; i < g_num_conns; i++) {
        if (g_conns[i].fd >= 0) {
            close(g_conns[i].fd);
        }
    }
    close(g_epfd);
    free(g_conns);

    return (g_verify_failures == 0 && g_errors == 0) ? 0 : 1;
}
