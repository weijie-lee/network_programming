/*
 * 01_nonblocking_demo.c - Demonstrate blocking vs non-blocking I/O
 *
 * This program creates a socket pair and shows the difference between
 * blocking and non-blocking read behavior using fcntl + O_NONBLOCK.
 *
 * Usage: ./01_nonblocking_demo
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <netinet/in.h>

/* Set a file descriptor to non-blocking mode using fcntl */
static int set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags == -1) {
        perror("fcntl F_GETFL");
        return -1;
    }

    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1) {
        perror("fcntl F_SETFL");
        return -1;
    }

    printf("[INFO] fd %d set to non-blocking mode\n", fd);
    return 0;
}

/* Restore a file descriptor to blocking mode */
static int set_blocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags == -1) {
        perror("fcntl F_GETFL");
        return -1;
    }

    if (fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) == -1) {
        perror("fcntl F_SETFL");
        return -1;
    }

    printf("[INFO] fd %d set to blocking mode\n", fd);
    return 0;
}

/* Check whether a file descriptor is non-blocking */
static int is_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags == -1) {
        perror("fcntl F_GETFL");
        return -1;
    }
    return (flags & O_NONBLOCK) != 0;
}

/* Demonstrate non-blocking read on a socket with no data available */
static void demo_nonblocking_read(void)
{
    int sv[2];

    printf("\n=== Demo: Non-blocking read when no data available ===\n");

    /* Create a connected socket pair for testing */
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == -1) {
        perror("socketpair");
        return;
    }

    printf("Created socket pair: sv[0]=%d, sv[1]=%d\n", sv[0], sv[1]);

    /* Set sv[0] to non-blocking */
    if (set_nonblocking(sv[0]) == -1) {
        close(sv[0]);
        close(sv[1]);
        return;
    }

    /* Attempt to read from sv[0] when there is no data */
    char buf[256];
    ssize_t n = read(sv[0], buf, sizeof(buf));

    if (n == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            printf("[EXPECTED] read() returned -1, errno=EAGAIN (%d): "
                   "no data available on non-blocking socket\n", errno);
        } else {
            perror("read (unexpected error)");
        }
    } else if (n == 0) {
        printf("read() returned 0: peer closed connection\n");
    } else {
        printf("read() returned %zd bytes (unexpected)\n", n);
    }

    close(sv[0]);
    close(sv[1]);
}

/* Demonstrate non-blocking read on a socket WITH data available */
static void demo_nonblocking_read_with_data(void)
{
    int sv[2];

    printf("\n=== Demo: Non-blocking read when data IS available ===\n");

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == -1) {
        perror("socketpair");
        return;
    }

    /* Set sv[0] to non-blocking */
    if (set_nonblocking(sv[0]) == -1) {
        close(sv[0]);
        close(sv[1]);
        return;
    }

    /* Write data to sv[1], so sv[0] has something to read */
    const char *msg = "Hello from the other side!";
    ssize_t written = write(sv[1], msg, strlen(msg));
    if (written == -1) {
        perror("write");
        close(sv[0]);
        close(sv[1]);
        return;
    }
    printf("Wrote %zd bytes to sv[1]\n", written);

    /* Now read from sv[0] - data should be available */
    char buf[256];
    memset(buf, 0, sizeof(buf));
    ssize_t n = read(sv[0], buf, sizeof(buf));

    if (n == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            printf("read() returned EAGAIN (unexpected - data should be there)\n");
        } else {
            perror("read");
        }
    } else if (n == 0) {
        printf("read() returned 0: peer closed\n");
    } else {
        printf("[SUCCESS] read() returned %zd bytes: \"%s\"\n", n, buf);
    }

    close(sv[0]);
    close(sv[1]);
}

/* Demonstrate the difference: peer close vs EAGAIN */
static void demo_peer_close_vs_eagain(void)
{
    int sv[2];

    printf("\n=== Demo: Distinguishing peer close (0) from EAGAIN (-1) ===\n");

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == -1) {
        perror("socketpair");
        return;
    }

    if (set_nonblocking(sv[0]) == -1) {
        close(sv[0]);
        close(sv[1]);
        return;
    }

    /* Close the peer side */
    close(sv[1]);
    printf("Closed sv[1] (peer socket)\n");

    /* Read from sv[0] - should get 0 (EOF), not EAGAIN */
    char buf[256];
    ssize_t n = read(sv[0], buf, sizeof(buf));

    if (n == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            printf("read() returned EAGAIN - no data but connection still open\n");
        } else {
            perror("read");
        }
    } else if (n == 0) {
        printf("[EXPECTED] read() returned 0: peer has closed the connection (EOF)\n");
        printf("  -> This is different from EAGAIN! EOF means the connection is gone.\n");
    } else {
        printf("read() returned %zd bytes (unexpected)\n", n);
    }

    close(sv[0]);
}

/* Demonstrate non-blocking write behavior */
static void demo_nonblocking_write(void)
{
    int sv[2];

    printf("\n=== Demo: Non-blocking write until buffer full ===\n");

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == -1) {
        perror("socketpair");
        return;
    }

    /* Set sv[0] to non-blocking for writing */
    if (set_nonblocking(sv[0]) == -1) {
        close(sv[0]);
        close(sv[1]);
        return;
    }

    /* Keep writing until the kernel buffer is full */
    char data[4096];
    memset(data, 'A', sizeof(data));

    size_t total = 0;
    int count = 0;

    while (1) {
        ssize_t n = write(sv[0], data, sizeof(data));
        if (n == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                printf("[EXPECTED] write() returned EAGAIN after %zu bytes "
                       "(%d writes) - send buffer full!\n", total, count);
                break;
            } else {
                perror("write");
                break;
            }
        }
        total += (size_t)n;
        count++;
    }

    close(sv[0]);
    close(sv[1]);
}

/* Show how to check and toggle blocking mode */
static void demo_toggle_mode(void)
{
    int sv[2];

    printf("\n=== Demo: Checking and toggling blocking mode ===\n");

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == -1) {
        perror("socketpair");
        return;
    }

    printf("sv[0] is %s\n",
           is_nonblocking(sv[0]) ? "NON-BLOCKING" : "BLOCKING");

    set_nonblocking(sv[0]);
    printf("sv[0] is %s\n",
           is_nonblocking(sv[0]) ? "NON-BLOCKING" : "BLOCKING");

    set_blocking(sv[0]);
    printf("sv[0] is %s\n",
           is_nonblocking(sv[0]) ? "NON-BLOCKING" : "BLOCKING");

    close(sv[0]);
    close(sv[1]);
}

int main(void)
{
    printf("========================================\n");
    printf("  Non-blocking I/O Demonstration\n");
    printf("========================================\n");

    demo_nonblocking_read();
    demo_nonblocking_read_with_data();
    demo_peer_close_vs_eagain();
    demo_nonblocking_write();
    demo_toggle_mode();

    printf("\n========================================\n");
    printf("  All demonstrations complete.\n");
    printf("========================================\n");

    return 0;
}
