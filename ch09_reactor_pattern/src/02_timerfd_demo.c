/**
 * 02_timerfd_demo.c - Demonstrate timerfd with epoll
 *
 * Creates a periodic timer that fires every second and an epoll loop
 * that reads the expiration count each time it triggers.
 */

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/epoll.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#define MAX_EVENTS     8
#define TOTAL_TICKS   10   /* stop after this many timer expirations */

/* Print the current wall-clock time for context. */
static void print_time(const char *prefix)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    printf("[%s] monotonic time: %ld.%03ld s\n",
           prefix, (long)ts.tv_sec, ts.tv_nsec / 1000000L);
}

int main(void)
{
    printf("=== timerfd demo ===\n\n");

    /* Create a timerfd based on CLOCK_MONOTONIC. */
    int tfd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (tfd < 0) {
        perror("timerfd_create");
        return 1;
    }
    printf("timerfd created: fd=%d\n", tfd);

    /* Arm the timer: first expiration after 1 second, then every 1 second. */
    struct itimerspec its;
    its.it_value.tv_sec     = 1;
    its.it_value.tv_nsec    = 0;
    its.it_interval.tv_sec  = 1;
    its.it_interval.tv_nsec = 0;

    if (timerfd_settime(tfd, 0, &its, NULL) < 0) {
        perror("timerfd_settime");
        close(tfd);
        return 1;
    }
    printf("timer armed: first=1s, interval=1s\n\n");

    /* Create epoll and register timerfd. */
    int epfd = epoll_create1(EPOLL_CLOEXEC);
    if (epfd < 0) {
        perror("epoll_create1");
        close(tfd);
        return 1;
    }

    struct epoll_event ev;
    ev.events  = EPOLLIN;
    ev.data.fd = tfd;
    if (epoll_ctl(epfd, EPOLL_CTL_ADD, tfd, &ev) < 0) {
        perror("epoll_ctl");
        close(tfd);
        close(epfd);
        return 1;
    }

    /* Event loop: process timer expirations. */
    int total_expirations = 0;
    struct epoll_event events[MAX_EVENTS];

    print_time("start");

    while (total_expirations < TOTAL_TICKS) {
        int n = epoll_wait(epfd, events, MAX_EVENTS, 5000);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            perror("epoll_wait");
            break;
        }
        if (n == 0) {
            printf("epoll_wait timed out (no timer events?)\n");
            continue;
        }

        for (int i = 0; i < n; i++) {
            if (events[i].data.fd == tfd) {
                uint64_t expirations;
                ssize_t s = read(tfd, &expirations, sizeof(expirations));
                if (s != sizeof(expirations)) {
                    perror("read timerfd");
                    continue;
                }
                total_expirations += (int)expirations;
                printf("  timer fired: expirations=%" PRIu64
                       " (total=%d)\n", expirations, total_expirations);
                print_time("tick");
            }
        }
    }

    /* Disarm the timer. */
    struct itimerspec disarm = {{0, 0}, {0, 0}};
    timerfd_settime(tfd, 0, &disarm, NULL);

    close(epfd);
    close(tfd);

    printf("\n=== timerfd demo complete (%d expirations) ===\n",
           total_expirations);
    return 0;
}
