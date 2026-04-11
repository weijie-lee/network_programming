/*
 * 02_epoll_et_server.c - epoll Edge Triggered echo server
 *
 * All client fds are set to non-blocking mode.
 * Uses EPOLLIN | EPOLLET | EPOLLRDHUP for client connections.
 * On EPOLLIN: loops read() until EAGAIN to drain the buffer.
 * On write:  loops write() until all data sent or EAGAIN.
 * Handles EPOLLRDHUP for clean client disconnect detection.
 *
 * Usage: ./02_epoll_et_server [port]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define DEFAULT_PORT    9002
#define MAX_EVENTS      1024
#define BUF_SIZE        4096

/* Set a file descriptor to non-blocking mode */
static int set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        perror("fcntl F_GETFL");
        return -1;
    }
    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        perror("fcntl F_SETFL");
        return -1;
    }
    return 0;
}

static int create_listen_socket(int port)
{
    int listenfd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenfd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    int opt = 1;
    if (setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(port);

    if (bind(listenfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    if (listen(listenfd, 128) < 0) {
        perror("listen");
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    return listenfd;
}

/* Send all data with non-blocking write loop */
static int send_all(int fd, const char *buf, ssize_t len)
{
    ssize_t total_sent = 0;

    while (total_sent < len) {
        ssize_t n = write(fd, buf + total_sent, len - total_sent);
        if (n > 0) {
            total_sent += n;
        } else if (n == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                /* Send buffer full - in a real server we'd buffer the rest
                 * and register EPOLLOUT. For simplicity, we retry. */
                continue;
            }
            if (errno == EINTR) {
                continue;
            }
            perror("write");
            return -1;
        }
    }
    return 0;
}

int main(int argc, char *argv[])
{
    int port = (argc > 1) ? atoi(argv[1]) : DEFAULT_PORT;

    int listenfd = create_listen_socket(port);

    /* Set listen socket to non-blocking for ET mode */
    if (set_nonblocking(listenfd) < 0) {
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    printf("[ET Server] Listening on port %d\n", port);

    /* Create epoll instance */
    int epfd = epoll_create1(EPOLL_CLOEXEC);
    if (epfd < 0) {
        perror("epoll_create1");
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    /* Register listen socket in ET mode */
    struct epoll_event ev;
    ev.events  = EPOLLIN | EPOLLET;
    ev.data.fd = listenfd;
    if (epoll_ctl(epfd, EPOLL_CTL_ADD, listenfd, &ev) < 0) {
        perror("epoll_ctl: listenfd");
        close(epfd);
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    struct epoll_event events[MAX_EVENTS];

    printf("[ET Server] Entering event loop...\n");

    while (1) {
        int nready = epoll_wait(epfd, events, MAX_EVENTS, -1);
        if (nready < 0) {
            if (errno == EINTR)
                continue;
            perror("epoll_wait");
            break;
        }

        for (int i = 0; i < nready; i++) {
            int fd = events[i].data.fd;
            uint32_t ev_mask = events[i].events;

            /* Handle errors first */
            if (ev_mask & EPOLLERR) {
                int err = 0;
                socklen_t errlen = sizeof(err);
                getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &errlen);
                fprintf(stderr, "[ET Server] Error on fd=%d: %s\n", fd, strerror(err));
                epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
                close(fd);
                continue;
            }

            /* Handle peer disconnect via EPOLLRDHUP */
            if (ev_mask & EPOLLRDHUP) {
                printf("[ET Server] Client fd=%d disconnected (RDHUP)\n", fd);
                epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
                close(fd);
                continue;
            }

            /* Handle hangup */
            if ((ev_mask & EPOLLHUP) && !(ev_mask & EPOLLIN)) {
                printf("[ET Server] HUP on fd=%d, closing\n", fd);
                epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
                close(fd);
                continue;
            }

            if (fd == listenfd) {
                /* ET mode: must accept all pending connections in a loop */
                while (1) {
                    struct sockaddr_in client_addr;
                    socklen_t addrlen = sizeof(client_addr);
                    int connfd = accept(listenfd, (struct sockaddr *)&client_addr, &addrlen);
                    if (connfd < 0) {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) {
                            break;  /* All pending connections accepted */
                        }
                        perror("accept");
                        break;
                    }

                    /* Set client fd to non-blocking */
                    if (set_nonblocking(connfd) < 0) {
                        close(connfd);
                        continue;
                    }

                    printf("[ET Server] New connection fd=%d from %s:%d\n",
                           connfd,
                           inet_ntoa(client_addr.sin_addr),
                           ntohs(client_addr.sin_port));

                    /* Register client fd with ET mode and RDHUP detection */
                    ev.events  = EPOLLIN | EPOLLET | EPOLLRDHUP;
                    ev.data.fd = connfd;
                    if (epoll_ctl(epfd, EPOLL_CTL_ADD, connfd, &ev) < 0) {
                        perror("epoll_ctl: connfd");
                        close(connfd);
                    }
                }

            } else if (ev_mask & EPOLLIN) {
                /* ET mode: must read until EAGAIN to drain the receive buffer */
                char buf[BUF_SIZE];

                while (1) {
                    ssize_t n = read(fd, buf, sizeof(buf));
                    if (n > 0) {
                        /* Echo back the data */
                        if (send_all(fd, buf, n) < 0) {
                            epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
                            close(fd);
                            break;
                        }
                    } else if (n == 0) {
                        /* Peer closed connection */
                        printf("[ET Server] Client fd=%d closed connection\n", fd);
                        epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
                        close(fd);
                        break;
                    } else {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) {
                            break;  /* All available data read */
                        }
                        if (errno == EINTR) {
                            continue;
                        }
                        perror("read");
                        epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
                        close(fd);
                        break;
                    }
                }
            }
        }
    }

    close(epfd);
    close(listenfd);
    return 0;
}
