/**
 * 01_eventfd_demo.c - Demonstrate eventfd for inter-thread notification
 *
 * Main thread creates an eventfd and monitors it via epoll.
 * A worker thread writes to the eventfd to wake up the main thread.
 */

#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#define MAX_EVENTS 8

struct worker_arg {
    int event_fd;
    int count;       /* number of notifications to send */
};

/* Worker thread: sends `count` notifications with 1-second intervals. */
static void *worker_thread(void *arg)
{
    struct worker_arg *wa = (struct worker_arg *)arg;

    for (int i = 0; i < wa->count; i++) {
        sleep(1);
        uint64_t val = (uint64_t)(i + 1);
        printf("[worker] sending notification #%d (value=%" PRIu64 ")\n",
               i + 1, val);
        if (write(wa->event_fd, &val, sizeof(val)) != sizeof(val)) {
            perror("write eventfd");
            break;
        }
    }

    printf("[worker] done sending notifications\n");
    return NULL;
}

int main(void)
{
    printf("=== eventfd demo ===\n\n");

    /* Create a non-blocking eventfd. */
    int efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (efd < 0) {
        perror("eventfd");
        return 1;
    }
    printf("[main] eventfd created: fd=%d\n", efd);

    /* Create epoll instance and register the eventfd. */
    int epfd = epoll_create1(EPOLL_CLOEXEC);
    if (epfd < 0) {
        perror("epoll_create1");
        close(efd);
        return 1;
    }

    struct epoll_event ev;
    ev.events  = EPOLLIN;
    ev.data.fd = efd;
    if (epoll_ctl(epfd, EPOLL_CTL_ADD, efd, &ev) < 0) {
        perror("epoll_ctl");
        close(efd);
        close(epfd);
        return 1;
    }

    /* Start worker thread. */
    struct worker_arg wa = { .event_fd = efd, .count = 5 };
    pthread_t tid;
    if (pthread_create(&tid, NULL, worker_thread, &wa) != 0) {
        perror("pthread_create");
        close(efd);
        close(epfd);
        return 1;
    }

    /* Main loop: wait for eventfd notifications via epoll. */
    int received = 0;
    struct epoll_event events[MAX_EVENTS];

    while (received < wa.count) {
        int n = epoll_wait(epfd, events, MAX_EVENTS, 5000 /* 5s timeout */);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            perror("epoll_wait");
            break;
        }
        if (n == 0) {
            printf("[main] epoll_wait timed out\n");
            continue;
        }

        for (int i = 0; i < n; i++) {
            if (events[i].data.fd == efd) {
                uint64_t val;
                ssize_t s = read(efd, &val, sizeof(val));
                if (s != sizeof(val)) {
                    perror("read eventfd");
                    continue;
                }
                received++;
                printf("[main] received eventfd notification: value=%" PRIu64
                       " (total received=%d)\n", val, received);
            }
        }
    }

    /* Clean up. */
    pthread_join(tid, NULL);
    close(epfd);
    close(efd);

    printf("\n=== eventfd demo complete ===\n");
    return 0;
}
