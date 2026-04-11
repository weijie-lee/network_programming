/**
 * test_reactor.c - Automated tests for the mini-reactor library
 *
 * Tests:
 *   1. Buffer operations (append, read, grow, compact)
 *   2. Echo server: fork server, connect multiple clients, verify echo
 *   3. Graceful shutdown
 *
 * Prints PASS/FAIL for each test.
 */

#include "mini_reactor.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Helpers                                                            */
/* ------------------------------------------------------------------ */

static int tests_run    = 0;
static int tests_passed = 0;

#define TEST(name)  do { tests_run++; printf("  TEST %-40s ", name); } while(0)
#define PASS()      do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg)   do { printf("[FAIL] %s\n", msg); } while(0)

#define ASSERT_EQ(a, b, msg) \
    do { if ((a) != (b)) { FAIL(msg); return; } } while(0)

#define ASSERT_STREQ(a, b, n, msg) \
    do { if (memcmp((a), (b), (n)) != 0) { FAIL(msg); return; } } while(0)

/* ------------------------------------------------------------------ */
/* Test 1: Buffer operations                                          */
/* ------------------------------------------------------------------ */

static void test_buffer_basic(void)
{
    TEST("buffer_init / destroy");
    struct buffer buf;
    int rc = buffer_init(&buf, 64);
    ASSERT_EQ(rc, 0, "buffer_init failed");
    ASSERT_EQ(buffer_readable_bytes(&buf), (size_t)0, "should be empty");
    ASSERT_EQ(buffer_writable_bytes(&buf), (size_t)64, "capacity mismatch");
    buffer_destroy(&buf);
    PASS();
}

static void test_buffer_append_retrieve(void)
{
    TEST("buffer_append / retrieve");
    struct buffer buf;
    buffer_init(&buf, 64);

    const char *msg = "hello world";
    buffer_append(&buf, msg, strlen(msg));
    ASSERT_EQ(buffer_readable_bytes(&buf), strlen(msg), "readable mismatch");
    ASSERT_STREQ(buffer_read_ptr(&buf), msg, strlen(msg), "data mismatch");

    buffer_retrieve(&buf, 5);  /* consume "hello" */
    ASSERT_EQ(buffer_readable_bytes(&buf), (size_t)6, "after retrieve");
    ASSERT_STREQ(buffer_read_ptr(&buf), " world", 6, "remaining data");

    buffer_retrieve_all(&buf);
    ASSERT_EQ(buffer_readable_bytes(&buf), (size_t)0, "after retrieve_all");

    buffer_destroy(&buf);
    PASS();
}

static void test_buffer_auto_grow(void)
{
    TEST("buffer_auto_grow");
    struct buffer buf;
    buffer_init(&buf, 16);

    /* Write more than initial capacity. */
    char big[256];
    memset(big, 'A', sizeof(big));
    int rc = buffer_append(&buf, big, sizeof(big));
    ASSERT_EQ(rc, 0, "append should succeed after grow");
    ASSERT_EQ(buffer_readable_bytes(&buf), sizeof(big), "readable after grow");
    ASSERT_STREQ(buffer_read_ptr(&buf), big, sizeof(big), "data after grow");

    buffer_destroy(&buf);
    PASS();
}

static void test_buffer_compact(void)
{
    TEST("buffer_compact");
    struct buffer buf;
    buffer_init(&buf, 64);

    char data[32];
    memset(data, 'X', sizeof(data));
    buffer_append(&buf, data, sizeof(data));

    /* Consume half, then compact. */
    buffer_retrieve(&buf, 16);
    ASSERT_EQ(buf.read_index, (size_t)16, "read_index before compact");

    buffer_compact(&buf);
    ASSERT_EQ(buf.read_index, (size_t)0, "read_index after compact");
    ASSERT_EQ(buffer_readable_bytes(&buf), (size_t)16, "readable after compact");

    buffer_destroy(&buf);
    PASS();
}

/* ------------------------------------------------------------------ */
/* Test 2: Echo server via fork                                       */
/* ------------------------------------------------------------------ */

/* Minimal echo server callbacks. */
static struct event_loop *child_loop = NULL;

static void echo_on_message(struct tcp_connection *conn, void *user_data)
{
    (void)user_data;
    size_t n = buffer_readable_bytes(&conn->input_buffer);
    if (n == 0) return;
    char *data = buffer_read_ptr(&conn->input_buffer);
    tcp_connection_send(conn, data, n);
    buffer_retrieve(&conn->input_buffer, n);
}

static void run_echo_server(int port)
{
    signal(SIGPIPE, SIG_IGN);
    child_loop = event_loop_create();
    struct tcp_server *srv = tcp_server_create(child_loop, port);
    tcp_server_set_message_callback(srv, echo_on_message);
    tcp_server_start(srv);
    event_loop_run(child_loop);
    tcp_server_destroy(srv);
    event_loop_destroy(child_loop);
}

static int connect_to(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((uint16_t)port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void test_echo_server(void)
{
    TEST("echo server (fork + multi-client)");

    int port = 19000 + (getpid() % 1000);  /* semi-random port */

    pid_t pid = fork();
    if (pid < 0) { FAIL("fork"); return; }

    if (pid == 0) {
        /* Child: run echo server, exit when killed. */
        run_echo_server(port);
        _exit(0);
    }

    /* Parent: give server time to start, then test. */
    usleep(200000);  /* 200 ms */

    int ok = 1;

    /* Connect 3 clients. */
    int fds[3];
    for (int i = 0; i < 3; i++) {
        fds[i] = connect_to(port);
        if (fds[i] < 0) { ok = 0; break; }
    }

    if (ok) {
        /* Send data from each client and verify echo. */
        const char *msgs[] = { "alpha\n", "beta\n", "gamma\n" };
        char recv_buf[128];

        for (int i = 0; i < 3 && ok; i++) {
            size_t len = strlen(msgs[i]);
            if (write(fds[i], msgs[i], len) != (ssize_t)len) {
                ok = 0; break;
            }
            usleep(50000);  /* 50 ms for echo to come back */
            ssize_t nr = read(fds[i], recv_buf, sizeof(recv_buf));
            if (nr != (ssize_t)len || memcmp(recv_buf, msgs[i], len) != 0)
                ok = 0;
        }
    }

    for (int i = 0; i < 3; i++)
        if (fds[i] >= 0) close(fds[i]);

    /* Kill the server child. */
    kill(pid, SIGTERM);
    waitpid(pid, NULL, 0);

    if (ok) { PASS(); } else { FAIL("echo mismatch or connection error"); }
}

/* ------------------------------------------------------------------ */
/* Test 3: Graceful shutdown                                          */
/* ------------------------------------------------------------------ */

static void test_graceful_shutdown(void)
{
    TEST("graceful shutdown");

    int port = 19100 + (getpid() % 1000);

    pid_t pid = fork();
    if (pid < 0) { FAIL("fork"); return; }

    if (pid == 0) {
        run_echo_server(port);
        _exit(0);
    }

    usleep(200000);

    int fd = connect_to(port);
    if (fd < 0) {
        kill(pid, SIGTERM);
        waitpid(pid, NULL, 0);
        FAIL("connect");
        return;
    }

    /* Send some data. */
    const char *msg = "shutdown test\n";
    write(fd, msg, strlen(msg));
    usleep(50000);

    char buf[128];
    ssize_t nr = read(fd, buf, sizeof(buf));
    int echo_ok = (nr == (ssize_t)strlen(msg) &&
                   memcmp(buf, msg, strlen(msg)) == 0);

    /* Graceful close: shut down our write side. */
    shutdown(fd, SHUT_WR);

    /* Read until EOF. */
    nr = read(fd, buf, sizeof(buf));
    int eof_ok = (nr == 0);

    close(fd);
    kill(pid, SIGTERM);
    waitpid(pid, NULL, 0);

    if (echo_ok && eof_ok) { PASS(); }
    else { FAIL("echo or EOF check failed"); }
}

/* ------------------------------------------------------------------ */
/* Main                                                               */
/* ------------------------------------------------------------------ */

int main(void)
{
    printf("=== mini-reactor test suite ===\n\n");

    printf("[buffer tests]\n");
    test_buffer_basic();
    test_buffer_append_retrieve();
    test_buffer_auto_grow();
    test_buffer_compact();

    printf("\n[server tests]\n");
    test_echo_server();
    test_graceful_shutdown();

    printf("\n=== results: %d/%d passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
