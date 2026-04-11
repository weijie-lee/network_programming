/*
 * test_echo.c - Automated test for the echo server logic
 *
 * Compile: gcc -Wall -Wextra -g -o test_echo test_echo.c
 * Run:     ./test_echo
 *
 * Forks a child as echo server, parent runs as client.
 * Tests multiple scenarios and prints PASS/FAIL for each.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define BUF_SIZE   65536
#define TEST_PORT  0      /* kernel-assigned port */

static int g_pass = 0;
static int g_fail = 0;

static void test_result(const char *name, int passed)
{
    if (passed) {
        printf("  [PASS] %s\n", name);
        g_pass++;
    } else {
        printf("  [FAIL] %s\n", name);
        g_fail++;
    }
}

/* Send all bytes reliably */
static ssize_t send_all(int fd, const char *buf, size_t len)
{
    size_t total = 0;
    while (total < len) {
        ssize_t n = send(fd, buf + total, len - total, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        total += n;
    }
    return (ssize_t)total;
}

/* Receive exactly 'expected' bytes */
static ssize_t recv_all(int fd, char *buf, size_t expected)
{
    size_t total = 0;
    while (total < expected) {
        ssize_t n = recv(fd, buf + total, expected - total, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return (ssize_t)total;  /* connection closed */
        total += n;
    }
    return (ssize_t)total;
}

/* -------------------------------------------------------
 * Echo server: runs in child process
 * Handles ONE client, then exits.
 * ------------------------------------------------------- */
static void run_echo_server(int listenfd)
{
    /* Accept one client */
    int connfd = accept(listenfd, NULL, NULL);
    if (connfd < 0) {
        perror("server: accept");
        exit(EXIT_FAILURE);
    }
    close(listenfd);

    /* Echo loop */
    char buf[BUF_SIZE];
    ssize_t n;
    while ((n = recv(connfd, buf, sizeof(buf), 0)) > 0) {
        const char *p = buf;
        ssize_t remaining = n;
        while (remaining > 0) {
            ssize_t w = send(connfd, p, remaining, MSG_NOSIGNAL);
            if (w < 0) {
                if (errno == EINTR) continue;
                goto done;
            }
            p += w;
            remaining -= w;
        }
    }

done:
    close(connfd);
    exit(0);
}

/* -------------------------------------------------------
 * Test runner: creates server, connects, runs tests
 * ------------------------------------------------------- */
int main(void)
{
    signal(SIGPIPE, SIG_IGN);

    printf("=== Echo Server Automated Tests ===\n\n");

    /* Create listening socket with kernel-assigned port */
    int listenfd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenfd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    int optval = 1;
    setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port        = htons(TEST_PORT);

    if (bind(listenfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        exit(EXIT_FAILURE);
    }

    /* Get assigned port */
    socklen_t alen = sizeof(addr);
    getsockname(listenfd, (struct sockaddr *)&addr, &alen);
    int port = ntohs(addr.sin_port);

    if (listen(listenfd, 5) < 0) {
        perror("listen");
        exit(EXIT_FAILURE);
    }

    printf("Test server on port %d\n\n", port);

    /* Fork child as echo server */
    pid_t server_pid = fork();
    if (server_pid < 0) {
        perror("fork");
        exit(EXIT_FAILURE);
    }

    if (server_pid == 0) {
        /* Child: run echo server */
        run_echo_server(listenfd);
        /* not reached */
    }

    /* Parent: run tests as client */
    close(listenfd);
    usleep(50000);  /* let server start */

    /* Connect to server */
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("client: socket");
        kill(server_pid, SIGTERM);
        exit(EXIT_FAILURE);
    }

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family      = AF_INET;
    serv_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    serv_addr.sin_port        = htons(port);

    if (connect(sockfd, (struct sockaddr *)&serv_addr,
                sizeof(serv_addr)) < 0) {
        perror("client: connect");
        kill(server_pid, SIGTERM);
        exit(EXIT_FAILURE);
    }

    char sendbuf[BUF_SIZE];
    char recvbuf[BUF_SIZE];

    /* -------------------------------------------------------
     * Test 1: Simple short message
     * ------------------------------------------------------- */
    {
        const char *msg = "Hello, Echo!";
        size_t len = strlen(msg);
        ssize_t s = send_all(sockfd, msg, len);
        ssize_t r = recv_all(sockfd, recvbuf, len);
        recvbuf[r > 0 ? r : 0] = '\0';
        test_result("Short message echo",
                    s == (ssize_t)len &&
                    r == (ssize_t)len &&
                    memcmp(msg, recvbuf, len) == 0);
    }

    /* -------------------------------------------------------
     * Test 2: Multiple messages in sequence
     * ------------------------------------------------------- */
    {
        const char *msgs[] = {"First", "Second", "Third"};
        int all_ok = 1;

        for (int i = 0; i < 3; i++) {
            size_t len = strlen(msgs[i]);
            send_all(sockfd, msgs[i], len);
            ssize_t r = recv_all(sockfd, recvbuf, len);
            recvbuf[r > 0 ? r : 0] = '\0';
            if (r != (ssize_t)len || memcmp(msgs[i], recvbuf, len) != 0) {
                all_ok = 0;
            }
        }
        test_result("Multiple sequential messages", all_ok);
    }

    /* -------------------------------------------------------
     * Test 3: Single-byte message
     * ------------------------------------------------------- */
    {
        const char *msg = "X";
        send_all(sockfd, msg, 1);
        ssize_t r = recv_all(sockfd, recvbuf, 1);
        test_result("Single byte message",
                    r == 1 && recvbuf[0] == 'X');
    }

    /* -------------------------------------------------------
     * Test 4: Binary data (including null bytes)
     * ------------------------------------------------------- */
    {
        char binary_msg[16];
        for (int i = 0; i < 16; i++)
            binary_msg[i] = (char)i;  /* includes \0 */

        send_all(sockfd, binary_msg, 16);
        ssize_t r = recv_all(sockfd, recvbuf, 16);
        test_result("Binary data with null bytes",
                    r == 16 && memcmp(binary_msg, recvbuf, 16) == 0);
    }

    /* -------------------------------------------------------
     * Test 5: Large message (32 KB)
     * ------------------------------------------------------- */
    {
        size_t large_len = 32768;
        /* Fill with a repeating pattern */
        for (size_t i = 0; i < large_len; i++)
            sendbuf[i] = (char)('A' + (i % 26));

        send_all(sockfd, sendbuf, large_len);
        ssize_t r = recv_all(sockfd, recvbuf, large_len);
        test_result("Large message (32 KB)",
                    r == (ssize_t)large_len &&
                    memcmp(sendbuf, recvbuf, large_len) == 0);
    }

    /* -------------------------------------------------------
     * Test 6: Message with special characters
     * ------------------------------------------------------- */
    {
        const char *msg = "Hello\r\n\tWorld\x01\xff";
        size_t len = strlen(msg);  /* careful: only up to first \0 but msg has none before \xff */
        /* Use explicit length for safety */
        len = 15;  /* "Hello\r\n\tWorld\x01\xff" */
        send_all(sockfd, msg, len);
        ssize_t r = recv_all(sockfd, recvbuf, len);
        test_result("Special characters (CR, LF, TAB, binary)",
                    r == (ssize_t)len &&
                    memcmp(msg, recvbuf, len) == 0);
    }

    /* -------------------------------------------------------
     * Test 7: Rapid fire - many small messages
     * ------------------------------------------------------- */
    {
        int all_ok = 1;
        for (int i = 0; i < 100; i++) {
            char msg[32];
            int len = snprintf(msg, sizeof(msg), "msg_%03d", i);
            send_all(sockfd, msg, len);
            ssize_t r = recv_all(sockfd, recvbuf, len);
            recvbuf[r > 0 ? r : 0] = '\0';
            if (r != len || memcmp(msg, recvbuf, len) != 0) {
                all_ok = 0;
                break;
            }
        }
        test_result("Rapid fire (100 small messages)", all_ok);
    }

    /* -------------------------------------------------------
     * Test 8: Verify server detects client disconnect
     * ------------------------------------------------------- */
    {
        /* Close connection and check server exits cleanly */
        close(sockfd);

        int status;
        pid_t wp = waitpid(server_pid, &status, 0);
        int server_ok = (wp == server_pid &&
                         WIFEXITED(status) &&
                         WEXITSTATUS(status) == 0);
        test_result("Server exits cleanly on client disconnect", server_ok);
        server_pid = -1;  /* mark as already waited */
    }

    /* -------------------------------------------------------
     * Summary
     * ------------------------------------------------------- */
    printf("\n=== Test Summary ===\n");
    printf("  Passed: %d\n", g_pass);
    printf("  Failed: %d\n", g_fail);
    printf("  Total:  %d\n", g_pass + g_fail);
    printf("  Result: %s\n", g_fail == 0 ? "ALL PASSED" : "SOME FAILED");

    /* Clean up server if still running */
    if (server_pid > 0) {
        kill(server_pid, SIGTERM);
        waitpid(server_pid, NULL, 0);
    }

    return g_fail == 0 ? 0 : 1;
}
