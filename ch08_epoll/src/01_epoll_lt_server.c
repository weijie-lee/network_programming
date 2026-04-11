/*
 * 01_epoll_lt_server.c - Basic epoll echo server in Level Triggered mode
 *
 * Demonstrates LT behavior: uses a small read buffer so that epoll_wait
 * fires multiple times for a single large message until the buffer is drained.
 *
 * Usage: ./01_epoll_lt_server [port]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define DEFAULT_PORT    9001
#define MAX_EVENTS      64
#define SMALL_BUF_SIZE  4    /* Intentionally small to show LT re-notification */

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

int main(int argc, char *argv[])
{
    int port = (argc > 1) ? atoi(argv[1]) : DEFAULT_PORT;

    int listenfd = create_listen_socket(port);
    printf("[LT Server] Listening on port %d (buffer size = %d bytes)\n",
           port, SMALL_BUF_SIZE);

    /* Create epoll instance */
    int epfd = epoll_create1(EPOLL_CLOEXEC);
    if (epfd < 0) {
        perror("epoll_create1");
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    /* Register listen socket - LT mode (default, no EPOLLET flag) */
    struct epoll_event ev;
    ev.events  = EPOLLIN;           /* Level Triggered is the default */
    ev.data.fd = listenfd;
    if (epoll_ctl(epfd, EPOLL_CTL_ADD, listenfd, &ev) < 0) {
        perror("epoll_ctl: listenfd");
        close(epfd);
        close(listenfd);
        exit(EXIT_FAILURE);
    }

    struct epoll_event events[MAX_EVENTS];
    int event_count = 0;

    printf("[LT Server] Entering event loop...\n");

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

            if (fd == listenfd) {
                /* Accept new connection */
                struct sockaddr_in client_addr;
                socklen_t addrlen = sizeof(client_addr);
                int connfd = accept(listenfd, (struct sockaddr *)&client_addr, &addrlen);
                if (connfd < 0) {
                    perror("accept");
                    continue;
                }

                printf("[LT Server] New connection fd=%d from %s:%d\n",
                       connfd,
                       inet_ntoa(client_addr.sin_addr),
                       ntohs(client_addr.sin_port));

                /* Register client fd in LT mode */
                ev.events  = EPOLLIN;
                ev.data.fd = connfd;
                if (epoll_ctl(epfd, EPOLL_CTL_ADD, connfd, &ev) < 0) {
                    perror("epoll_ctl: connfd");
                    close(connfd);
                }

            } else if (events[i].events & EPOLLIN) {
                /* Read data - intentionally small buffer to show LT re-triggering */
                char buf[SMALL_BUF_SIZE];
                ssize_t n = read(fd, buf, sizeof(buf));

                event_count++;
                printf("[LT Server] epoll_wait fired #%d for fd=%d, read %zd bytes\n",
                       event_count, fd, n);

                if (n > 0) {
                    /* Echo back what we read */
                    ssize_t written = write(fd, buf, n);
                    if (written < 0) {
                        perror("write");
                        epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
                        close(fd);
                    }
                } else if (n == 0) {
                    /* Client closed connection */
                    printf("[LT Server] Client fd=%d disconnected\n", fd);
                    epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
                    close(fd);
                } else {
                    perror("read");
                    epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
                    close(fd);
                }
            }

            /* Handle error events */
            if (events[i].events & (EPOLLERR | EPOLLHUP)) {
                if (fd != listenfd) {
                    printf("[LT Server] Error/HUP on fd=%d, closing\n", fd);
                    epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
                    close(fd);
                }
            }
        }
    }

    close(epfd);
    close(listenfd);
    return 0;
}
