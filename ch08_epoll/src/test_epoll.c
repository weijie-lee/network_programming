/*
 * test_epoll.c - Automated test for the ET echo server
 *
 * 1. Forks the ET echo server (04_epoll_et_echo_server) as a child process
 * 2. Connects multiple clients concurrently
 * 3. Sends/receives test data and verifies correctness
 * 4. Tests disconnect handling
 * 5. Prints PASS/FAIL for each test case
 * 6. Cleans up server process on exit
 *
 * Usage: ./test_epoll
 *   (Requires 04_epoll_et_echo_server binary in the same bin/ directory)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define TEST_PORT       19999
#define SERVER_BIN      "./bin/04_epoll_et_echo_server"
#define NUM_CLIENTS     20
#define BUF_SIZE        4096
#define MSG_SIZE        128

static pid_t g_server_pid = -1;
static int   g_pass = 0;
static int   g_fail = 0;

#define TEST_ASSERT(cond, name) do { \
    if (cond) { \
        printf("  [PASS] %s\n", name); \
        g_pass++; \
    } else { \
        printf("  [FAIL] %s\n", name); \
        g_fail++; \
    } \
} while (0)

/* Start the ET echo server as a child process */
static int start_server(void)
{
    g_server_pid = fork();
    if (g_server_pid < 0) {
        perror("fork");
        return -1;
    }

    if (g_server_pid == 0) {
        /* Child: redirect stdout/stderr to /dev/null to keep test output clean */
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }

        char port_str[16];
        snprintf(port_str, sizeof(port_str), "%d", TEST_PORT);
        execl(SERVER_BIN, SERVER_BIN, port_str, NULL);
        perror("execl");
        _exit(1);
    }

    /* Parent: wait for server to start */
    usleep(300000);  /* 300ms */

    /* Verify server is running */
    int status;
    pid_t ret = waitpid(g_server_pid, &status, WNOHANG);
    if (ret != 0) {
        fprintf(stderr, "Server failed to start\n");
        g_server_pid = -1;
        return -1;
    }

    return 0;
}

static void stop_server(void)
{
    if (g_server_pid > 0) {
        kill(g_server_pid, SIGINT);
        usleep(200000);  /* 200ms for graceful shutdown */

        int status;
        pid_t ret = waitpid(g_server_pid, &status, WNOHANG);
        if (ret == 0) {
            /* Still running, force kill */
            kill(g_server_pid, SIGKILL);
            waitpid(g_server_pid, &status, 0);
        }
        g_server_pid = -1;
    }
}

/* Connect to the test server, returns socket fd or -1 */
static int connect_to_server(void)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(TEST_PORT);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Send all data reliably */
static int send_all(int fd, const char *buf, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = write(fd, buf + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        sent += n;
    }
    return 0;
}

/* Receive exactly len bytes with timeout */
static int recv_exact(int fd, char *buf, size_t len, int timeout_ms)
{
    /* Set receive timeout */
    struct timeval tv;
    tv.tv_sec  = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    size_t total = 0;
    while (total < len) {
        ssize_t n = read(fd, buf + total, len - total);
        if (n <= 0) return -1;
        total += n;
    }
    return 0;
}

/* ---- Test Cases ---- */

/* Test 1: Single client echo */
static void test_single_echo(void)
{
    printf("\nTest 1: Single client echo\n");

    int fd = connect_to_server();
    TEST_ASSERT(fd >= 0, "Connect to server");
    if (fd < 0) return;

    const char *msg = "Hello, epoll ET server!";
    int len = strlen(msg);
    char recv_buf[BUF_SIZE];

    int ret = send_all(fd, msg, len);
    TEST_ASSERT(ret == 0, "Send message");

    ret = recv_exact(fd, recv_buf, len, 2000);
    TEST_ASSERT(ret == 0, "Receive echo");

    if (ret == 0) {
        recv_buf[len] = '\0';
        TEST_ASSERT(memcmp(msg, recv_buf, len) == 0, "Echo data matches");
    }

    close(fd);
}

/* Test 2: Multiple messages on single connection */
static void test_multiple_messages(void)
{
    printf("\nTest 2: Multiple messages on single connection\n");

    int fd = connect_to_server();
    TEST_ASSERT(fd >= 0, "Connect to server");
    if (fd < 0) return;

    int all_ok = 1;
    for (int i = 0; i < 100; i++) {
        char msg[MSG_SIZE];
        char recv_buf[MSG_SIZE];
        int len = snprintf(msg, sizeof(msg), "Message-%04d", i);

        if (send_all(fd, msg, len) < 0) { all_ok = 0; break; }
        if (recv_exact(fd, recv_buf, len, 2000) < 0) { all_ok = 0; break; }
        if (memcmp(msg, recv_buf, len) != 0) { all_ok = 0; break; }
    }

    TEST_ASSERT(all_ok, "100 sequential messages echoed correctly");
    close(fd);
}

/* Test 3: Concurrent clients */
static void test_concurrent_clients(void)
{
    printf("\nTest 3: Concurrent clients (%d connections)\n", NUM_CLIENTS);

    int fds[NUM_CLIENTS];
    int connected = 0;

    /* Connect all clients */
    for (int i = 0; i < NUM_CLIENTS; i++) {
        fds[i] = connect_to_server();
        if (fds[i] >= 0) connected++;
    }
    TEST_ASSERT(connected == NUM_CLIENTS, "All clients connected");

    /* Each client sends a unique message */
    char msgs[NUM_CLIENTS][MSG_SIZE];
    int lens[NUM_CLIENTS];
    int send_ok = 1;

    for (int i = 0; i < NUM_CLIENTS; i++) {
        if (fds[i] < 0) continue;
        lens[i] = snprintf(msgs[i], MSG_SIZE, "Client-%02d-TestData", i);
        if (send_all(fds[i], msgs[i], lens[i]) < 0) {
            send_ok = 0;
        }
    }
    TEST_ASSERT(send_ok, "All clients sent messages");

    /* Receive and verify echoes */
    int recv_ok = 1;
    int verify_ok = 1;
    for (int i = 0; i < NUM_CLIENTS; i++) {
        if (fds[i] < 0) continue;
        char recv_buf[MSG_SIZE];
        if (recv_exact(fds[i], recv_buf, lens[i], 2000) < 0) {
            recv_ok = 0;
            continue;
        }
        if (memcmp(msgs[i], recv_buf, lens[i]) != 0) {
            verify_ok = 0;
        }
    }
    TEST_ASSERT(recv_ok, "All clients received echoes");
    TEST_ASSERT(verify_ok, "All echoes verified correct");

    /* Cleanup */
    for (int i = 0; i < NUM_CLIENTS; i++) {
        if (fds[i] >= 0) close(fds[i]);
    }
}

/* Test 4: Large message echo */
static void test_large_message(void)
{
    printf("\nTest 4: Large message echo\n");

    int fd = connect_to_server();
    TEST_ASSERT(fd >= 0, "Connect to server");
    if (fd < 0) return;

    /* Create a 16KB message */
    int msg_len = 16384;
    char *msg = malloc(msg_len);
    char *recv_buf = malloc(msg_len);
    TEST_ASSERT(msg != NULL && recv_buf != NULL, "Allocate buffers");

    if (!msg || !recv_buf) {
        free(msg);
        free(recv_buf);
        close(fd);
        return;
    }

    /* Fill with pattern */
    for (int i = 0; i < msg_len; i++) {
        msg[i] = 'A' + (i % 26);
    }

    int ret = send_all(fd, msg, msg_len);
    TEST_ASSERT(ret == 0, "Send 16KB message");

    ret = recv_exact(fd, recv_buf, msg_len, 5000);
    TEST_ASSERT(ret == 0, "Receive 16KB echo");

    if (ret == 0) {
        TEST_ASSERT(memcmp(msg, recv_buf, msg_len) == 0, "16KB echo data matches");
    }

    free(msg);
    free(recv_buf);
    close(fd);
}

/* Test 5: Disconnect handling */
static void test_disconnect(void)
{
    printf("\nTest 5: Disconnect handling\n");

    /* Connect and then immediately close */
    int fd1 = connect_to_server();
    TEST_ASSERT(fd1 >= 0, "Connect client 1");
    if (fd1 >= 0) close(fd1);

    /* Connect, send partial data, then close */
    int fd2 = connect_to_server();
    TEST_ASSERT(fd2 >= 0, "Connect client 2");
    if (fd2 >= 0) {
        write(fd2, "partial", 7);
        close(fd2);
    }

    /* Brief pause for server to process disconnects */
    usleep(100000);

    /* Server should still be accepting new connections */
    int fd3 = connect_to_server();
    TEST_ASSERT(fd3 >= 0, "Server still accepts after disconnects");

    if (fd3 >= 0) {
        const char *msg = "still-alive";
        int len = strlen(msg);
        char recv_buf[64];

        send_all(fd3, msg, len);
        int ret = recv_exact(fd3, recv_buf, len, 2000);
        TEST_ASSERT(ret == 0, "Echo works after client disconnects");

        if (ret == 0) {
            TEST_ASSERT(memcmp(msg, recv_buf, len) == 0, "Echo correct after disconnects");
        }
        close(fd3);
    }
}

/* Test 6: Rapid connect/disconnect */
static void test_rapid_connect_disconnect(void)
{
    printf("\nTest 6: Rapid connect/disconnect (50 cycles)\n");

    int success = 0;
    for (int i = 0; i < 50; i++) {
        int fd = connect_to_server();
        if (fd >= 0) {
            const char *msg = "rapid-test";
            int len = strlen(msg);
            char recv_buf[32];

            if (send_all(fd, msg, len) == 0 &&
                recv_exact(fd, recv_buf, len, 2000) == 0 &&
                memcmp(msg, recv_buf, len) == 0) {
                success++;
            }
            close(fd);
        }
    }

    TEST_ASSERT(success == 50, "All 50 rapid connect/echo/disconnect cycles succeeded");
}

int main(void)
{
    printf("============================================\n");
    printf("  Automated Test Suite for ET Echo Server\n");
    printf("============================================\n");

    /* Start the server */
    printf("\nStarting server (%s) on port %d...\n", SERVER_BIN, TEST_PORT);
    if (start_server() < 0) {
        fprintf(stderr, "Failed to start server. Make sure to compile first (make)\n");
        return EXIT_FAILURE;
    }
    printf("Server started (pid=%d)\n", g_server_pid);

    /* Run test cases */
    test_single_echo();
    test_multiple_messages();
    test_concurrent_clients();
    test_large_message();
    test_disconnect();
    test_rapid_connect_disconnect();

    /* Stop server */
    printf("\nStopping server...\n");
    stop_server();

    /* Summary */
    printf("\n============================================\n");
    printf("  Test Summary: %d passed, %d failed\n", g_pass, g_fail);
    printf("============================================\n");

    if (g_fail == 0) {
        printf("  RESULT: ALL TESTS PASSED\n");
    } else {
        printf("  RESULT: SOME TESTS FAILED\n");
    }
    printf("============================================\n");

    return (g_fail == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
