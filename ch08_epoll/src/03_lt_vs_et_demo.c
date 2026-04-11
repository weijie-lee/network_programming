/*
 * 03_lt_vs_et_demo.c - Clear demonstration of LT vs ET behavior
 *
 * The server reads only 1 byte at a time from a small buffer.
 * A built-in client sends a multi-byte message.
 *
 * LT mode: epoll_wait fires multiple times until buffer is drained.
 * ET mode: epoll_wait fires only once; remaining data stays in buffer.
 *
 * Prints event counts to clearly show the difference.
 *
 * Usage: ./03_lt_vs_et_demo
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define LT_PORT         9010
#define ET_PORT         9011
#define MAX_EVENTS      16
#define TEST_MESSAGE    "HELLO"   /* 5-byte message */
#define READ_SIZE       1         /* Read only 1 byte per event */

static int set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static int create_listen_socket(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { perror("socket"); exit(1); }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {0};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind"); exit(1);
    }
    if (listen(fd, 5) < 0) {
        perror("listen"); exit(1);
    }
    return fd;
}

/*
 * Run the server side of the demo.
 * Returns the number of times epoll_wait returned events for the client fd.
 */
static int run_server_test(int port, int use_et)
{
    const char *mode = use_et ? "ET" : "LT";
    int listenfd = create_listen_socket(port);

    if (use_et) {
        set_nonblocking(listenfd);
    }

    int epfd = epoll_create1(EPOLL_CLOEXEC);
    if (epfd < 0) { perror("epoll_create1"); exit(1); }

    struct epoll_event ev;
    ev.events  = EPOLLIN | (use_et ? EPOLLET : 0);
    ev.data.fd = listenfd;
    epoll_ctl(epfd, EPOLL_CTL_ADD, listenfd, &ev);

    struct epoll_event events[MAX_EVENTS];
    int event_count = 0;
    int client_fd = -1;
    int got_client = 0;
    int rounds = 0;
    int max_rounds = 20;  /* Safety limit to prevent infinite loop */

    printf("\n===== %s Mode Test (port %d) =====\n", mode, port);
    printf("  Message: \"%s\" (%zu bytes)\n", TEST_MESSAGE, strlen(TEST_MESSAGE));
    printf("  Read size: %d byte per epoll_wait event\n", READ_SIZE);

    while (rounds < max_rounds) {
        /* Use a short timeout so we can detect when ET stops firing */
        int nready = epoll_wait(epfd, events, MAX_EVENTS, got_client ? 500 : 5000);
        if (nready < 0) {
            if (errno == EINTR) continue;
            perror("epoll_wait");
            break;
        }

        if (nready == 0 && got_client) {
            /* Timeout with no events - we're done */
            printf("  [%s] epoll_wait timed out (no more events)\n", mode);
            break;
        }

        for (int i = 0; i < nready; i++) {
            int fd = events[i].data.fd;

            if (fd == listenfd) {
                /* Accept connection */
                client_fd = accept(listenfd, NULL, NULL);
                if (client_fd < 0) {
                    if (errno == EAGAIN) break;
                    perror("accept");
                    continue;
                }
                if (use_et) {
                    set_nonblocking(client_fd);
                }

                ev.events  = EPOLLIN | (use_et ? EPOLLET : 0);
                ev.data.fd = client_fd;
                epoll_ctl(epfd, EPOLL_CTL_ADD, client_fd, &ev);
                got_client = 1;
                printf("  [%s] Client connected (fd=%d)\n", mode, client_fd);

            } else if (fd == client_fd && (events[i].events & EPOLLIN)) {
                /* Read only 1 byte to demonstrate the difference */
                char buf[READ_SIZE];
                ssize_t n = read(fd, buf, sizeof(buf));
                event_count++;
                rounds++;

                if (n > 0) {
                    printf("  [%s] Event #%d: read byte '%c' (0x%02x)\n",
                           mode, event_count, buf[0], (unsigned char)buf[0]);
                } else if (n == 0) {
                    printf("  [%s] Event #%d: client closed\n", mode, event_count);
                    epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
                    close(fd);
                    client_fd = -1;
                    goto done;
                } else {
                    if (errno == EAGAIN) {
                        printf("  [%s] Event #%d: EAGAIN (no more data)\n",
                               mode, event_count);
                    }
                }
            }
        }
    }

done:
    printf("  [%s] Total EPOLLIN events fired: %d\n", mode, event_count);
    printf("  [%s] Expected for %zu byte message with %d byte reads:\n",
           mode, strlen(TEST_MESSAGE), READ_SIZE);
    if (use_et) {
        printf("  [%s]   ET: 1 event (only fires on state change)\n", mode);
    } else {
        printf("  [%s]   LT: %zu events (fires while data remains)\n",
               mode, strlen(TEST_MESSAGE));
    }

    if (client_fd >= 0) close(client_fd);
    close(epfd);
    close(listenfd);
    return event_count;
}

/* Simple client: connect and send the test message, then wait */
static void run_client(int port)
{
    /* Small delay to ensure server is ready */
    usleep(100000);

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { perror("client socket"); exit(1); }

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("client connect");
        close(fd);
        exit(1);
    }

    /* Send the test message all at once */
    write(fd, TEST_MESSAGE, strlen(TEST_MESSAGE));

    /* Keep connection open long enough for server to process */
    sleep(2);
    close(fd);
}

int main(void)
{
    printf("==============================================\n");
    printf("  LT vs ET Behavior Demonstration\n");
    printf("==============================================\n");

    /* --- Test LT mode --- */
    pid_t lt_client = fork();
    if (lt_client == 0) {
        run_client(LT_PORT);
        exit(0);
    }

    int lt_events = run_server_test(LT_PORT, 0);
    waitpid(lt_client, NULL, 0);

    /* --- Test ET mode --- */
    pid_t et_client = fork();
    if (et_client == 0) {
        run_client(ET_PORT);
        exit(0);
    }

    int et_events = run_server_test(ET_PORT, 1);
    waitpid(et_client, NULL, 0);

    /* --- Summary --- */
    printf("\n==============================================\n");
    printf("  SUMMARY\n");
    printf("==============================================\n");
    printf("  Message size:    %zu bytes\n", strlen(TEST_MESSAGE));
    printf("  Read per event:  %d byte\n", READ_SIZE);
    printf("  LT events fired: %d  (keeps notifying until buffer empty)\n", lt_events);
    printf("  ET events fired: %d  (notifies once on state change)\n", et_events);
    printf("\n");
    printf("  Key takeaway:\n");
    printf("    LT: safe, simple - data won't be lost even with small reads\n");
    printf("    ET: efficient, fewer wakeups - but MUST drain buffer completely\n");
    printf("==============================================\n");

    return 0;
}
