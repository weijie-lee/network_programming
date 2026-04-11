/*
 * 01_socket_options.c - Demonstrate setting/getting major socket options
 *
 * Shows SO_REUSEADDR, SO_REUSEPORT, SO_KEEPALIVE, TCP_NODELAY, SO_LINGER,
 * SO_SNDBUF, SO_RCVBUF, SO_SNDTIMEO, SO_RCVTIMEO, and TCP keepalive params.
 *
 * Usage: ./01_socket_options
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>

/* Print a separator line */
static void print_section(const char *title)
{
    printf("\n========== %s ==========\n", title);
}

/* Get and print an integer socket option */
static int get_int_opt(int fd, int level, int optname, const char *name)
{
    int val = 0;
    socklen_t len = sizeof(val);
    if (getsockopt(fd, level, optname, &val, &len) < 0) {
        perror(name);
        return -1;
    }
    printf("  %-20s = %d\n", name, val);
    return val;
}

/* Set an integer socket option and print before/after */
static void set_int_opt(int fd, int level, int optname, const char *name, int newval)
{
    int oldval = 0;
    socklen_t len = sizeof(oldval);
    getsockopt(fd, level, optname, &oldval, &len);

    if (setsockopt(fd, level, optname, &newval, sizeof(newval)) < 0) {
        perror(name);
        return;
    }

    int actual = 0;
    len = sizeof(actual);
    getsockopt(fd, level, optname, &actual, &len);

    printf("  %-20s: %d -> requested %d -> actual %d\n",
           name, oldval, newval, actual);
}

/* Get and print a timeval socket option */
static void get_timeval_opt(int fd, int level, int optname, const char *name)
{
    struct timeval tv = {0, 0};
    socklen_t len = sizeof(tv);
    if (getsockopt(fd, level, optname, &tv, &len) < 0) {
        perror(name);
        return;
    }
    printf("  %-20s = %ld.%06ld sec\n", name, (long)tv.tv_sec, (long)tv.tv_usec);
}

/* Set a timeval socket option and print before/after */
static void set_timeval_opt(int fd, int level, int optname, const char *name,
                            int sec, int usec)
{
    struct timeval old = {0, 0};
    socklen_t len = sizeof(old);
    getsockopt(fd, level, optname, &old, &len);

    struct timeval tv;
    tv.tv_sec = sec;
    tv.tv_usec = usec;

    if (setsockopt(fd, level, optname, &tv, sizeof(tv)) < 0) {
        perror(name);
        return;
    }

    struct timeval actual = {0, 0};
    len = sizeof(actual);
    getsockopt(fd, level, optname, &actual, &len);

    printf("  %-20s: %ld.%06ld -> requested %d.%06d -> actual %ld.%06ld sec\n",
           name, (long)old.tv_sec, (long)old.tv_usec,
           sec, usec,
           (long)actual.tv_sec, (long)actual.tv_usec);
}

/* Get and print SO_LINGER */
static void get_linger_opt(int fd, const char *name)
{
    struct linger lg = {0, 0};
    socklen_t len = sizeof(lg);
    if (getsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, &len) < 0) {
        perror(name);
        return;
    }
    printf("  %-20s = onoff=%d, linger=%d sec\n", name, lg.l_onoff, lg.l_linger);
}

/* Set SO_LINGER and print before/after */
static void set_linger_opt(int fd, int onoff, int linger_sec)
{
    struct linger old = {0, 0};
    socklen_t len = sizeof(old);
    getsockopt(fd, SOL_SOCKET, SO_LINGER, &old, &len);

    struct linger lg;
    lg.l_onoff = onoff;
    lg.l_linger = linger_sec;

    if (setsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg)) < 0) {
        perror("SO_LINGER");
        return;
    }

    struct linger actual = {0, 0};
    len = sizeof(actual);
    getsockopt(fd, SOL_SOCKET, SO_LINGER, &actual, &len);

    printf("  SO_LINGER          : onoff=%d,linger=%d -> requested onoff=%d,linger=%d"
           " -> actual onoff=%d,linger=%d\n",
           old.l_onoff, old.l_linger, onoff, linger_sec,
           actual.l_onoff, actual.l_linger);
}

int main(void)
{
    printf("=== Socket Options Demo ===\n");

    /* Create a TCP socket */
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return 1;
    }
    printf("Created TCP socket fd=%d\n", fd);

    /* --- Show default values --- */
    print_section("Default Socket Options");

    printf("[SOL_SOCKET level]\n");
    get_int_opt(fd, SOL_SOCKET, SO_REUSEADDR, "SO_REUSEADDR");
    get_int_opt(fd, SOL_SOCKET, SO_REUSEPORT, "SO_REUSEPORT");
    get_int_opt(fd, SOL_SOCKET, SO_KEEPALIVE, "SO_KEEPALIVE");
    get_int_opt(fd, SOL_SOCKET, SO_SNDBUF, "SO_SNDBUF");
    get_int_opt(fd, SOL_SOCKET, SO_RCVBUF, "SO_RCVBUF");
    get_linger_opt(fd, "SO_LINGER");
    get_timeval_opt(fd, SOL_SOCKET, SO_SNDTIMEO, "SO_SNDTIMEO");
    get_timeval_opt(fd, SOL_SOCKET, SO_RCVTIMEO, "SO_RCVTIMEO");

    /* Read-only options */
    get_int_opt(fd, SOL_SOCKET, SO_TYPE, "SO_TYPE");
    get_int_opt(fd, SOL_SOCKET, SO_ERROR, "SO_ERROR");

    printf("\n[IPPROTO_TCP level]\n");
    get_int_opt(fd, IPPROTO_TCP, TCP_NODELAY, "TCP_NODELAY");
    get_int_opt(fd, IPPROTO_TCP, TCP_KEEPIDLE, "TCP_KEEPIDLE");
    get_int_opt(fd, IPPROTO_TCP, TCP_KEEPINTVL, "TCP_KEEPINTVL");
    get_int_opt(fd, IPPROTO_TCP, TCP_KEEPCNT, "TCP_KEEPCNT");

    /* --- Set new values --- */
    print_section("Setting New Values");

    printf("[SOL_SOCKET level]\n");
    set_int_opt(fd, SOL_SOCKET, SO_REUSEADDR, "SO_REUSEADDR", 1);
    set_int_opt(fd, SOL_SOCKET, SO_REUSEPORT, "SO_REUSEPORT", 1);
    set_int_opt(fd, SOL_SOCKET, SO_KEEPALIVE, "SO_KEEPALIVE", 1);

    /* Buffer sizes: note kernel doubles the value */
    set_int_opt(fd, SOL_SOCKET, SO_SNDBUF, "SO_SNDBUF", 131072);  /* 128KB */
    set_int_opt(fd, SOL_SOCKET, SO_RCVBUF, "SO_RCVBUF", 131072);  /* 128KB */

    /* Linger: enable with 5 second timeout */
    set_linger_opt(fd, 1, 5);

    /* Timeouts */
    set_timeval_opt(fd, SOL_SOCKET, SO_SNDTIMEO, "SO_SNDTIMEO", 3, 0);
    set_timeval_opt(fd, SOL_SOCKET, SO_RCVTIMEO, "SO_RCVTIMEO", 5, 0);

    printf("\n[IPPROTO_TCP level]\n");
    set_int_opt(fd, IPPROTO_TCP, TCP_NODELAY, "TCP_NODELAY", 1);
    set_int_opt(fd, IPPROTO_TCP, TCP_KEEPIDLE, "TCP_KEEPIDLE", 60);
    set_int_opt(fd, IPPROTO_TCP, TCP_KEEPINTVL, "TCP_KEEPINTVL", 10);
    set_int_opt(fd, IPPROTO_TCP, TCP_KEEPCNT, "TCP_KEEPCNT", 3);

    /* --- Verify final values --- */
    print_section("Final Verification");

    printf("[SOL_SOCKET level]\n");
    get_int_opt(fd, SOL_SOCKET, SO_REUSEADDR, "SO_REUSEADDR");
    get_int_opt(fd, SOL_SOCKET, SO_REUSEPORT, "SO_REUSEPORT");
    get_int_opt(fd, SOL_SOCKET, SO_KEEPALIVE, "SO_KEEPALIVE");
    get_int_opt(fd, SOL_SOCKET, SO_SNDBUF, "SO_SNDBUF");
    get_int_opt(fd, SOL_SOCKET, SO_RCVBUF, "SO_RCVBUF");
    get_linger_opt(fd, "SO_LINGER");
    get_timeval_opt(fd, SOL_SOCKET, SO_SNDTIMEO, "SO_SNDTIMEO");
    get_timeval_opt(fd, SOL_SOCKET, SO_RCVTIMEO, "SO_RCVTIMEO");

    printf("\n[IPPROTO_TCP level]\n");
    get_int_opt(fd, IPPROTO_TCP, TCP_NODELAY, "TCP_NODELAY");
    get_int_opt(fd, IPPROTO_TCP, TCP_KEEPIDLE, "TCP_KEEPIDLE");
    get_int_opt(fd, IPPROTO_TCP, TCP_KEEPINTVL, "TCP_KEEPINTVL");
    get_int_opt(fd, IPPROTO_TCP, TCP_KEEPCNT, "TCP_KEEPCNT");

    /* --- Demonstrate hard close (linger=0) --- */
    print_section("Hard Close (SO_LINGER l_linger=0)");
    set_linger_opt(fd, 1, 0);
    get_linger_opt(fd, "SO_LINGER");
    printf("  With l_onoff=1, l_linger=0: close() sends RST, no TIME_WAIT\n");

    close(fd);
    printf("\nSocket closed. Done.\n");

    return 0;
}
