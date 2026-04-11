/*
 * test_select_poll.c - Automated test for select and poll echo servers
 *
 * Test procedure:
 *   1. Fork the select echo server on a test port
 *   2. Connect multiple clients concurrently (using fork)
 *   3. Each client sends a unique message and verifies the echo
 *   4. Verify all clients are handled correctly
 *   5. Repeat the same test for the poll echo server
 *   6. Print PASS/FAIL for each test
 *   7. Clean up all child processes
 *
 * Usage: ./test_select_poll
 *        (Requires 03_select_echo_server and 04_poll_echo_server in bin/)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/select.h>
#include <sys/time.h>
#include <arpa/inet.h>
#include <netinet/in.h>

#define SELECT_SERVER_PORT  19000
#define POLL_SERVER_PORT    19001
#define NUM_CLIENTS         5
#define BUF_SIZE            256
#define SERVER_STARTUP_MS   300000   /* 300ms in usec for server startup */

/* Path to server binaries (relative to bin/ directory) */
#define SELECT_SERVER_BIN   "./bin/03_select_echo_server"
#define POLL_SERVER_BIN     "./bin/04_poll_echo_server"

static int g_pass_count = 0;
static int g_fail_count = 0;

static void report(const char *test_name, int passed)
{
    if (passed) {
        printf("  [PASS] %s\n", test_name);
        g_pass_count++;
    } else {
        printf("  [FAIL] %s\n", test_name);
        g_fail_count++;
    }
}

/* Connect to localhost on the given port; returns fd or -1 */
static int connect_to(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == -1) return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == -1) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Wait for the server to accept connections (retry with backoff) */
static int wait_for_server(int port, int max_retries)
{
    for (int i = 0; i < max_retries; i++) {
        int fd = connect_to(port);
        if (fd >= 0) {
            close(fd);
            return 0;
        }
        usleep(100000);  /* 100ms */
    }
    return -1;
}

/*
 * Run a single echo test client:
 *   - Connect to the server
 *   - Send a unique message
 *   - Read the echo response
 *   - Verify it matches
 *   Returns 0 on success, -1 on failure.
 */
static int run_echo_client(int port, int client_id)
{
    int fd = connect_to(port);
    if (fd == -1) {
        fprintf(stderr, "    Client %d: connect failed: %s\n",
                client_id, strerror(errno));
        return -1;
    }

    /* Send a unique message */
    char send_buf[BUF_SIZE];
    snprintf(send_buf, sizeof(send_buf), "Hello from client %d!", client_id);
    size_t send_len = strlen(send_buf);

    ssize_t w = write(fd, send_buf, send_len);
    if (w != (ssize_t)send_len) {
        fprintf(stderr, "    Client %d: write failed\n", client_id);
        close(fd);
        return -1;
    }

    /* Read the echo response (with timeout using select) */
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(fd, &rfds);

    struct timeval tv;
    tv.tv_sec = 3;
    tv.tv_usec = 0;

    int ret = select(fd + 1, &rfds, NULL, NULL, &tv);
    if (ret <= 0) {
        fprintf(stderr, "    Client %d: no response (timeout or error)\n",
                client_id);
        close(fd);
        return -1;
    }

    char recv_buf[BUF_SIZE];
    memset(recv_buf, 0, sizeof(recv_buf));
    ssize_t n = read(fd, recv_buf, sizeof(recv_buf) - 1);
    close(fd);

    if (n <= 0) {
        fprintf(stderr, "    Client %d: read failed or empty\n", client_id);
        return -1;
    }

    recv_buf[n] = '\0';

    /* Verify the echo matches */
    if (strcmp(send_buf, recv_buf) != 0) {
        fprintf(stderr, "    Client %d: mismatch! sent=\"%s\" recv=\"%s\"\n",
                client_id, send_buf, recv_buf);
        return -1;
    }

    return 0;
}

/*
 * Test an echo server:
 *   1. Fork the server process
 *   2. Fork NUM_CLIENTS client processes
 *   3. Each client sends/receives and exits with status 0 (pass) or 1 (fail)
 *   4. Collect results from all clients
 *   5. Kill the server
 */
static int test_echo_server(const char *server_bin, int port,
                            const char *server_name)
{
    printf("\n--- Testing %s on port %d ---\n", server_name, port);

    /* Fork the server */
    pid_t server_pid = fork();
    if (server_pid == -1) {
        perror("fork server");
        return -1;
    }

    if (server_pid == 0) {
        /* Child: exec the server */
        char port_str[16];
        snprintf(port_str, sizeof(port_str), "%d", port);

        /* Redirect stdout/stderr to /dev/null to keep test output clean */
        freopen("/dev/null", "w", stdout);
        freopen("/dev/null", "w", stderr);

        execl(server_bin, server_bin, port_str, (char *)NULL);
        perror("execl");
        _exit(EXIT_FAILURE);
    }

    /* Wait for the server to start */
    if (wait_for_server(port, 20) == -1) {
        fprintf(stderr, "  Server failed to start on port %d\n", port);
        kill(server_pid, SIGTERM);
        waitpid(server_pid, NULL, 0);
        return -1;
    }

    printf("  Server started (pid=%d)\n", server_pid);

    /* Fork multiple client processes */
    pid_t client_pids[NUM_CLIENTS];
    for (int i = 0; i < NUM_CLIENTS; i++) {
        client_pids[i] = fork();
        if (client_pids[i] == -1) {
            perror("fork client");
            /* Kill already-started clients and the server */
            for (int j = 0; j < i; j++) {
                kill(client_pids[j], SIGTERM);
                waitpid(client_pids[j], NULL, 0);
            }
            kill(server_pid, SIGTERM);
            waitpid(server_pid, NULL, 0);
            return -1;
        }

        if (client_pids[i] == 0) {
            /* Child: run the echo test */
            int result = run_echo_client(port, i);
            _exit(result == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
        }
    }

    /* Parent: collect client results */
    int all_passed = 1;
    for (int i = 0; i < NUM_CLIENTS; i++) {
        int status;
        waitpid(client_pids[i], &status, 0);
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            fprintf(stderr, "  Client %d FAILED\n", i);
            all_passed = 0;
        }
    }

    /* Test: connect and disconnect rapidly */
    printf("  Testing rapid connect/disconnect...\n");
    for (int i = 0; i < 5; i++) {
        int fd = connect_to(port);
        if (fd >= 0) {
            close(fd);
        } else {
            fprintf(stderr, "  Rapid connect %d failed\n", i);
            all_passed = 0;
        }
    }

    /* Test: send multiple messages on a single connection */
    printf("  Testing multiple messages on single connection...\n");
    {
        int fd = connect_to(port);
        if (fd >= 0) {
            for (int i = 0; i < 3; i++) {
                char msg[64];
                snprintf(msg, sizeof(msg), "msg%d", i);
                size_t mlen = strlen(msg);

                if (write(fd, msg, mlen) != (ssize_t)mlen) {
                    all_passed = 0;
                    break;
                }

                /* Small delay to ensure echo arrives */
                usleep(50000);

                char rbuf[64];
                memset(rbuf, 0, sizeof(rbuf));
                ssize_t rn = read(fd, rbuf, sizeof(rbuf) - 1);
                if (rn <= 0 || strcmp(msg, rbuf) != 0) {
                    fprintf(stderr, "  Multi-msg test: sent=\"%s\" got=\"%s\"\n",
                            msg, rbuf);
                    all_passed = 0;
                    break;
                }
            }
            close(fd);
        } else {
            all_passed = 0;
        }
    }

    /* Kill the server */
    kill(server_pid, SIGTERM);
    waitpid(server_pid, NULL, 0);
    printf("  Server stopped.\n");

    return all_passed ? 0 : -1;
}

int main(void)
{
    printf("========================================\n");
    printf("  Select & Poll Echo Server Tests\n");
    printf("========================================\n");

    /* Ignore SIGPIPE */
    signal(SIGPIPE, SIG_IGN);

    /* Test 1: Select echo server - basic concurrent echo */
    {
        int result = test_echo_server(SELECT_SERVER_BIN, SELECT_SERVER_PORT,
                                      "Select Echo Server");
        report("Select server: concurrent echo from multiple clients",
               result == 0);
    }

    /* Test 2: Poll echo server - basic concurrent echo */
    {
        int result = test_echo_server(POLL_SERVER_BIN, POLL_SERVER_PORT,
                                      "Poll Echo Server");
        report("Poll server: concurrent echo from multiple clients",
               result == 0);
    }

    /* Test 3: Select server - connection after disconnect */
    {
        printf("\n--- Testing Select server: reconnection ---\n");

        pid_t server_pid = fork();
        if (server_pid == 0) {
            char port_str[16];
            snprintf(port_str, sizeof(port_str), "%d", SELECT_SERVER_PORT + 10);
            freopen("/dev/null", "w", stdout);
            freopen("/dev/null", "w", stderr);
            execl(SELECT_SERVER_BIN, SELECT_SERVER_BIN, port_str, (char *)NULL);
            _exit(EXIT_FAILURE);
        }

        int port = SELECT_SERVER_PORT + 10;
        int passed = 1;

        if (wait_for_server(port, 20) == -1) {
            passed = 0;
        } else {
            /* Connect, send, disconnect, then reconnect */
            for (int round = 0; round < 3; round++) {
                if (run_echo_client(port, round) != 0) {
                    passed = 0;
                    break;
                }
            }
        }

        kill(server_pid, SIGTERM);
        waitpid(server_pid, NULL, 0);
        report("Select server: reconnection after disconnect", passed);
    }

    /* Test 4: Poll server - connection after disconnect */
    {
        printf("\n--- Testing Poll server: reconnection ---\n");

        pid_t server_pid = fork();
        if (server_pid == 0) {
            char port_str[16];
            snprintf(port_str, sizeof(port_str), "%d", POLL_SERVER_PORT + 10);
            freopen("/dev/null", "w", stdout);
            freopen("/dev/null", "w", stderr);
            execl(POLL_SERVER_BIN, POLL_SERVER_BIN, port_str, (char *)NULL);
            _exit(EXIT_FAILURE);
        }

        int port = POLL_SERVER_PORT + 10;
        int passed = 1;

        if (wait_for_server(port, 20) == -1) {
            passed = 0;
        } else {
            for (int round = 0; round < 3; round++) {
                if (run_echo_client(port, round) != 0) {
                    passed = 0;
                    break;
                }
            }
        }

        kill(server_pid, SIGTERM);
        waitpid(server_pid, NULL, 0);
        report("Poll server: reconnection after disconnect", passed);
    }

    /* Summary */
    printf("\n========================================\n");
    printf("  Results: %d passed, %d failed\n",
           g_pass_count, g_fail_count);
    printf("========================================\n");

    if (g_fail_count > 0) {
        printf("  *** SOME TESTS FAILED ***\n");
        return EXIT_FAILURE;
    }

    printf("  ALL TESTS PASSED\n");
    return EXIT_SUCCESS;
}
