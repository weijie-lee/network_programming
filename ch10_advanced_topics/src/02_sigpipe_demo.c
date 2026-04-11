/*
 * 02_sigpipe_demo.c - Demonstrate SIGPIPE and three solutions to handle it
 *
 * Scenario: Server closes connection, client writes -> SIGPIPE
 * Solution 1: signal(SIGPIPE, SIG_IGN) - global ignore
 * Solution 2: sigaction - more portable signal handling
 * Solution 3: MSG_NOSIGNAL flag - per-call suppression
 *
 * Usage: ./02_sigpipe_demo
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/wait.h>

#define BASE_PORT 19100

/* Create a server socket, bind, listen on given port */
static int create_server(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        return -1;
    }

    if (listen(fd, 5) < 0) {
        perror("listen");
        close(fd);
        return -1;
    }

    return fd;
}

/* Connect to localhost:port */
static int connect_to(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        return -1;
    }

    return fd;
}

/*
 * Test 1: No SIGPIPE handling - the process will be killed
 * We fork a child to demonstrate this safely.
 */
static void test_no_handling(void)
{
    printf("\n=== Test 1: No SIGPIPE handling (child process killed) ===\n");

    int port = BASE_PORT;
    int srv_fd = create_server(port);
    if (srv_fd < 0) return;

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        close(srv_fd);
        return;
    }

    if (pid == 0) {
        /* Child: acts as client with no SIGPIPE handling */
        close(srv_fd);

        /* Restore default SIGPIPE handler in child */
        signal(SIGPIPE, SIG_DFL);

        int cli_fd = connect_to(port);
        if (cli_fd < 0) _exit(1);

        /* Wait for server to close the connection */
        usleep(200000);

        /* First write: may succeed (goes into send buffer, triggers RST from peer) */
        char buf[64] = "Hello after close";
        ssize_t n = write(cli_fd, buf, strlen(buf));
        printf("  [Child] First write returned: %zd (errno=%d: %s)\n",
               n, errno, strerror(errno));

        /* Small delay for RST to arrive */
        usleep(100000);

        /* Second write: triggers SIGPIPE since peer sent RST */
        n = write(cli_fd, buf, strlen(buf));
        printf("  [Child] Second write returned: %zd (errno=%d: %s)\n",
               n, errno, strerror(errno));
        printf("  [Child] If you see this, SIGPIPE was not fatal\n");

        close(cli_fd);
        _exit(0);
    }

    /* Parent: acts as server, accept and immediately close */
    int cli_fd = accept(srv_fd, NULL, NULL);
    if (cli_fd >= 0) {
        close(cli_fd);  /* Close immediately -> client will get SIGPIPE */
    }

    int status;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status)) {
        printf("  [Parent] Child killed by signal %d", WTERMSIG(status));
        if (WTERMSIG(status) == SIGPIPE)
            printf(" (SIGPIPE)");
        printf("\n");
    } else {
        printf("  [Parent] Child exited with status %d\n", WEXITSTATUS(status));
    }

    close(srv_fd);
}

/*
 * Test 2: signal(SIGPIPE, SIG_IGN) - global ignore
 */
static void test_signal_ignore(void)
{
    printf("\n=== Test 2: signal(SIGPIPE, SIG_IGN) ===\n");

    int port = BASE_PORT + 1;
    int srv_fd = create_server(port);
    if (srv_fd < 0) return;

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        close(srv_fd);
        return;
    }

    if (pid == 0) {
        close(srv_fd);

        /* Solution 1: Ignore SIGPIPE globally */
        signal(SIGPIPE, SIG_IGN);
        printf("  [Client] Installed signal(SIGPIPE, SIG_IGN)\n");

        int cli_fd = connect_to(port);
        if (cli_fd < 0) _exit(1);

        usleep(200000);

        char buf[64] = "Hello after close";
        ssize_t n = write(cli_fd, buf, strlen(buf));
        printf("  [Client] First write returned: %zd (errno=%d: %s)\n",
               n, errno, strerror(errno));

        usleep(100000);

        errno = 0;
        n = write(cli_fd, buf, strlen(buf));
        printf("  [Client] Second write returned: %zd (errno=%d: %s)\n",
               n, errno, strerror(errno));

        if (n < 0 && errno == EPIPE)
            printf("  [Client] Got EPIPE as expected (SIGPIPE was ignored)\n");

        close(cli_fd);
        _exit(0);
    }

    int cli_fd = accept(srv_fd, NULL, NULL);
    if (cli_fd >= 0) close(cli_fd);

    int status;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status)) {
        printf("  [Parent] Child killed by signal %d\n", WTERMSIG(status));
    } else {
        printf("  [Parent] Child exited normally with status %d\n", WEXITSTATUS(status));
    }

    close(srv_fd);
}

/*
 * Test 3: sigaction - more portable way to ignore SIGPIPE
 */
static void test_sigaction(void)
{
    printf("\n=== Test 3: sigaction(SIGPIPE, SIG_IGN) ===\n");

    int port = BASE_PORT + 2;
    int srv_fd = create_server(port);
    if (srv_fd < 0) return;

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        close(srv_fd);
        return;
    }

    if (pid == 0) {
        close(srv_fd);

        /* Solution 2: Use sigaction to ignore SIGPIPE */
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = SIG_IGN;
        sa.sa_flags = 0;
        sigemptyset(&sa.sa_mask);
        if (sigaction(SIGPIPE, &sa, NULL) < 0) {
            perror("sigaction");
            _exit(1);
        }
        printf("  [Client] Installed sigaction(SIGPIPE, SIG_IGN)\n");

        int cli_fd = connect_to(port);
        if (cli_fd < 0) _exit(1);

        usleep(200000);

        char buf[64] = "Hello after close";
        ssize_t n = write(cli_fd, buf, strlen(buf));
        printf("  [Client] First write returned: %zd (errno=%d: %s)\n",
               n, errno, strerror(errno));

        usleep(100000);

        errno = 0;
        n = write(cli_fd, buf, strlen(buf));
        printf("  [Client] Second write returned: %zd (errno=%d: %s)\n",
               n, errno, strerror(errno));

        if (n < 0 && errno == EPIPE)
            printf("  [Client] Got EPIPE as expected (SIGPIPE was ignored via sigaction)\n");

        close(cli_fd);
        _exit(0);
    }

    int cli_fd = accept(srv_fd, NULL, NULL);
    if (cli_fd >= 0) close(cli_fd);

    int status;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status)) {
        printf("  [Parent] Child killed by signal %d\n", WTERMSIG(status));
    } else {
        printf("  [Parent] Child exited normally with status %d\n", WEXITSTATUS(status));
    }

    close(srv_fd);
}

/*
 * Test 4: MSG_NOSIGNAL flag - per-call suppression
 */
static void test_msg_nosignal(void)
{
    printf("\n=== Test 4: MSG_NOSIGNAL flag ===\n");

    int port = BASE_PORT + 3;
    int srv_fd = create_server(port);
    if (srv_fd < 0) return;

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        close(srv_fd);
        return;
    }

    if (pid == 0) {
        close(srv_fd);

        /* Restore default SIGPIPE to prove MSG_NOSIGNAL works per-call */
        signal(SIGPIPE, SIG_DFL);
        printf("  [Client] SIGPIPE handler is SIG_DFL, using MSG_NOSIGNAL on send()\n");

        int cli_fd = connect_to(port);
        if (cli_fd < 0) _exit(1);

        usleep(200000);

        /* Solution 3: Use MSG_NOSIGNAL flag with send() */
        char buf[64] = "Hello after close";
        ssize_t n = send(cli_fd, buf, strlen(buf), MSG_NOSIGNAL);
        printf("  [Client] First send(MSG_NOSIGNAL) returned: %zd (errno=%d: %s)\n",
               n, errno, strerror(errno));

        usleep(100000);

        errno = 0;
        n = send(cli_fd, buf, strlen(buf), MSG_NOSIGNAL);
        printf("  [Client] Second send(MSG_NOSIGNAL) returned: %zd (errno=%d: %s)\n",
               n, errno, strerror(errno));

        if (n < 0 && errno == EPIPE)
            printf("  [Client] Got EPIPE as expected (MSG_NOSIGNAL suppressed SIGPIPE)\n");

        close(cli_fd);
        _exit(0);
    }

    int cli_fd = accept(srv_fd, NULL, NULL);
    if (cli_fd >= 0) close(cli_fd);

    int status;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status)) {
        printf("  [Parent] Child killed by signal %d\n", WTERMSIG(status));
    } else {
        printf("  [Parent] Child exited normally with status %d\n", WEXITSTATUS(status));
    }

    close(srv_fd);
}

int main(void)
{
    printf("=== SIGPIPE Demo ===\n");
    printf("Demonstrates what happens when writing to a closed connection\n");
    printf("and three solutions to handle SIGPIPE.\n");

    test_no_handling();
    test_signal_ignore();
    test_sigaction();
    test_msg_nosignal();

    printf("\n=== Summary ===\n");
    printf("Solution 1: signal(SIGPIPE, SIG_IGN) - simplest, global\n");
    printf("Solution 2: sigaction(SIGPIPE, SIG_IGN) - more portable\n");
    printf("Solution 3: MSG_NOSIGNAL on send() - per-call, best for libraries\n");
    printf("All solutions cause write/send to return -1 with errno=EPIPE\n");

    return 0;
}
