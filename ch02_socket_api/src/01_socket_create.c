/*
 * 01_socket_create.c - Demonstrate socket creation and fd properties
 *
 * Compile: gcc -Wall -Wextra -g -o 01_socket_create 01_socket_create.c
 * Run:     ./01_socket_create
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <errno.h>

/* Read and print the symlink target of /proc/self/fd/<fd> */
static void show_fd_info(int fd)
{
    char path[64];
    char link[256];
    ssize_t len;

    snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
    len = readlink(path, link, sizeof(link) - 1);
    if (len < 0) {
        fprintf(stderr, "  readlink(%s): %s\n", path, strerror(errno));
        return;
    }
    link[len] = '\0';
    printf("  /proc/self/fd/%d -> %s\n", fd, link);
}

int main(void)
{
    int tcp_fd, udp_fd, raw_fd;

    /* -------------------------------------------------------
     * 1. Create a TCP socket (SOCK_STREAM)
     * ------------------------------------------------------- */
    printf("=== Creating sockets of different types ===\n\n");

    tcp_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (tcp_fd < 0) {
        perror("socket(SOCK_STREAM)");
        exit(EXIT_FAILURE);
    }
    printf("[TCP]  SOCK_STREAM fd = %d\n", tcp_fd);
    show_fd_info(tcp_fd);

    /* -------------------------------------------------------
     * 2. Create a UDP socket (SOCK_DGRAM)
     * ------------------------------------------------------- */
    udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp_fd < 0) {
        perror("socket(SOCK_DGRAM)");
        close(tcp_fd);
        exit(EXIT_FAILURE);
    }
    printf("[UDP]  SOCK_DGRAM  fd = %d\n", udp_fd);
    show_fd_info(udp_fd);

    /* -------------------------------------------------------
     * 3. Create a RAW socket (SOCK_RAW) - requires root
     * ------------------------------------------------------- */
    raw_fd = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (raw_fd < 0) {
        if (errno == EPERM || errno == EACCES) {
            printf("[RAW]  SOCK_RAW    fd = FAILED (need root privileges)\n");
            printf("  errno = %d (%s)\n", errno, strerror(errno));
        } else {
            perror("socket(SOCK_RAW)");
        }
    } else {
        printf("[RAW]  SOCK_RAW    fd = %d\n", raw_fd);
        show_fd_info(raw_fd);
    }

    /* -------------------------------------------------------
     * 4. Show that socket fds are just file descriptors
     *    Standard fds: 0=stdin, 1=stdout, 2=stderr
     *    Sockets get the next available numbers.
     * ------------------------------------------------------- */
    printf("\n=== Socket is just a file descriptor ===\n");
    printf("stdin  fd = 0\n");
    show_fd_info(0);
    printf("stdout fd = 1\n");
    show_fd_info(1);
    printf("stderr fd = 2\n");
    show_fd_info(2);
    printf("tcp    fd = %d  (next available after stderr)\n", tcp_fd);
    printf("udp    fd = %d\n", udp_fd);

    /* -------------------------------------------------------
     * 5. Demonstrate that closing a socket frees its fd
     * ------------------------------------------------------- */
    printf("\n=== Closing TCP socket (fd %d) and creating a new one ===\n",
           tcp_fd);
    close(tcp_fd);

    /* The freed fd number may be reused */
    int new_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (new_fd < 0) {
        perror("socket(new SOCK_STREAM)");
    } else {
        printf("New TCP socket fd = %d (kernel reuses lowest available fd)\n",
               new_fd);
        show_fd_info(new_fd);
        close(new_fd);
    }

    /* -------------------------------------------------------
     * 6. Clean up remaining sockets
     * ------------------------------------------------------- */
    printf("\n=== Cleanup ===\n");
    close(udp_fd);
    printf("Closed UDP socket (fd %d)\n", udp_fd);
    if (raw_fd >= 0) {
        close(raw_fd);
        printf("Closed RAW socket (fd %d)\n", raw_fd);
    }

    printf("\nAll sockets closed. Done.\n");
    return 0;
}
