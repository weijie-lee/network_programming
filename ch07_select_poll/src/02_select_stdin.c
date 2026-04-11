/*
 * 02_select_stdin.c - Use select() to monitor stdin with timeout
 *
 * Demonstrates the basic select pattern:
 *   1. Initialize fd_set
 *   2. Set timeout
 *   3. Call select()
 *   4. Check return value and act accordingly
 *
 * Usage: ./02_select_stdin
 *        Type something within the timeout, or wait for timeout.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/select.h>

#define TIMEOUT_SEC  5
#define BUF_SIZE     1024

int main(void)
{
    printf("========================================\n");
    printf("  select() stdin monitor demo\n");
    printf("========================================\n");
    printf("You have %d seconds to type something.\n", TIMEOUT_SEC);
    printf("Press Ctrl+D to signal EOF, Ctrl+C to quit.\n\n");

    int round = 0;

    while (1) {
        round++;
        printf("[Round %d] Waiting up to %d seconds for input...\n",
               round, TIMEOUT_SEC);

        /*
         * IMPORTANT: fd_set and timeval must be re-initialized every
         * iteration because select() modifies both on Linux.
         */
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(STDIN_FILENO, &read_fds);

        struct timeval tv;
        tv.tv_sec = TIMEOUT_SEC;
        tv.tv_usec = 0;

        /*
         * nfds = highest fd + 1.
         * stdin is fd 0, so nfds = 1.
         */
        int ret = select(STDIN_FILENO + 1, &read_fds, NULL, NULL, &tv);

        if (ret == -1) {
            if (errno == EINTR) {
                printf("  select() interrupted by signal, retrying...\n");
                continue;
            }
            perror("select");
            exit(EXIT_FAILURE);
        }

        if (ret == 0) {
            /* Timeout - no fd became ready */
            printf("  >>> TIMEOUT! No input received in %d seconds.\n\n",
                   TIMEOUT_SEC);
            continue;
        }

        /* ret > 0: at least one fd is ready */
        if (FD_ISSET(STDIN_FILENO, &read_fds)) {
            char buf[BUF_SIZE];
            ssize_t n = read(STDIN_FILENO, buf, sizeof(buf) - 1);

            if (n == -1) {
                perror("read");
                exit(EXIT_FAILURE);
            }

            if (n == 0) {
                /* EOF on stdin (user pressed Ctrl+D) */
                printf("  >>> EOF received. Goodbye!\n");
                break;
            }

            buf[n] = '\0';

            /* Remove trailing newline for cleaner output */
            if (n > 0 && buf[n - 1] == '\n') {
                buf[n - 1] = '\0';
            }

            printf("  >>> You typed (%zd bytes): \"%s\"\n\n", n, buf);
        }
    }

    return 0;
}
