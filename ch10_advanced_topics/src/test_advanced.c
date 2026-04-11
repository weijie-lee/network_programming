/*
 * test_advanced.c - Automated tests for Chapter 10 advanced topics
 *
 * Tests:
 * 1. Socket options: set and verify
 * 2. SIGPIPE handling
 * 3. sendfile server: fork server, request file, verify content
 * 4. readv/writev: fork server/client, send with writev, verify with readv
 *
 * Usage: ./test_advanced
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <sys/sendfile.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>

#define TEST_PORT_BASE 19600

static int tests_run = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST_ASSERT(cond, msg) do { \
    tests_run++; \
    if (cond) { \
        tests_passed++; \
        printf("  [PASS] %s\n", msg); \
    } else { \
        tests_failed++; \
        printf("  [FAIL] %s\n", msg); \
    } \
} while (0)

/* Helper: create a listening socket on localhost:port */
static int make_server(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    if (listen(fd, 5) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Helper: connect to localhost:port */
static int make_client(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* ========== Test 1: Socket Options ========== */
static void test_socket_options(void)
{
    printf("\n=== Test 1: Socket Options ===\n");

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    TEST_ASSERT(fd >= 0, "Create TCP socket");

    /* Test SO_REUSEADDR */
    int opt = 1;
    int rc = setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    TEST_ASSERT(rc == 0, "Set SO_REUSEADDR=1");

    int val = 0;
    socklen_t len = sizeof(val);
    getsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &val, &len);
    TEST_ASSERT(val == 1, "Verify SO_REUSEADDR==1");

    /* Test SO_KEEPALIVE */
    opt = 1;
    rc = setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &opt, sizeof(opt));
    TEST_ASSERT(rc == 0, "Set SO_KEEPALIVE=1");

    val = 0;
    len = sizeof(val);
    getsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &val, &len);
    TEST_ASSERT(val == 1, "Verify SO_KEEPALIVE==1");

    /* Test TCP_NODELAY */
    opt = 1;
    rc = setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));
    TEST_ASSERT(rc == 0, "Set TCP_NODELAY=1");

    val = 0;
    len = sizeof(val);
    getsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &val, &len);
    TEST_ASSERT(val == 1, "Verify TCP_NODELAY==1");

    /* Test TCP_KEEPIDLE */
    int idle = 30;
    rc = setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
    TEST_ASSERT(rc == 0, "Set TCP_KEEPIDLE=30");

    val = 0;
    len = sizeof(val);
    getsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &val, &len);
    TEST_ASSERT(val == 30, "Verify TCP_KEEPIDLE==30");

    /* Test SO_SNDBUF (kernel doubles the value) */
    int sndbuf = 65536;
    rc = setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
    TEST_ASSERT(rc == 0, "Set SO_SNDBUF=65536");

    val = 0;
    len = sizeof(val);
    getsockopt(fd, SOL_SOCKET, SO_SNDBUF, &val, &len);
    TEST_ASSERT(val >= 65536, "Verify SO_SNDBUF >= 65536 (kernel may double)");

    /* Test SO_RCVBUF */
    int rcvbuf = 65536;
    rc = setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
    TEST_ASSERT(rc == 0, "Set SO_RCVBUF=65536");

    val = 0;
    len = sizeof(val);
    getsockopt(fd, SOL_SOCKET, SO_RCVBUF, &val, &len);
    TEST_ASSERT(val >= 65536, "Verify SO_RCVBUF >= 65536 (kernel may double)");

    /* Test SO_LINGER */
    struct linger lg = {1, 5};
    rc = setsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg));
    TEST_ASSERT(rc == 0, "Set SO_LINGER onoff=1, linger=5");

    struct linger lg2 = {0, 0};
    len = sizeof(lg2);
    getsockopt(fd, SOL_SOCKET, SO_LINGER, &lg2, &len);
    TEST_ASSERT(lg2.l_onoff == 1 && lg2.l_linger == 5,
                "Verify SO_LINGER onoff==1, linger==5");

    /* Test SO_RCVTIMEO */
    struct timeval tv = {3, 0};
    rc = setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    TEST_ASSERT(rc == 0, "Set SO_RCVTIMEO=3s");

    struct timeval tv2 = {0, 0};
    len = sizeof(tv2);
    getsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv2, &len);
    TEST_ASSERT(tv2.tv_sec == 3, "Verify SO_RCVTIMEO==3s");

    /* Test SO_TYPE (read-only) */
    val = 0;
    len = sizeof(val);
    getsockopt(fd, SOL_SOCKET, SO_TYPE, &val, &len);
    TEST_ASSERT(val == SOCK_STREAM, "Verify SO_TYPE==SOCK_STREAM");

    close(fd);
}

/* ========== Test 2: SIGPIPE Handling ========== */
static void test_sigpipe(void)
{
    printf("\n=== Test 2: SIGPIPE Handling ===\n");

    int port = TEST_PORT_BASE;
    int srv_fd = make_server(port);
    TEST_ASSERT(srv_fd >= 0, "Create test server for SIGPIPE");

    pid_t pid = fork();
    if (pid == 0) {
        /* Child: client with SIGPIPE ignored */
        close(srv_fd);
        signal(SIGPIPE, SIG_IGN);

        int cli_fd = make_client(port);
        if (cli_fd < 0) _exit(1);

        /* Wait for server to close */
        usleep(200000);

        /* Write to closed connection */
        char buf[] = "test data";
        write(cli_fd, buf, sizeof(buf));
        usleep(100000);

        errno = 0;
        ssize_t n = write(cli_fd, buf, sizeof(buf));
        /* Should get EPIPE, not killed by SIGPIPE */
        if (n < 0 && errno == EPIPE)
            _exit(0);  /* Success: got EPIPE */
        else
            _exit(2);  /* Unexpected */

        close(cli_fd);
        _exit(0);
    }

    /* Parent: accept and close immediately */
    int cli_fd = accept(srv_fd, NULL, NULL);
    if (cli_fd >= 0) close(cli_fd);

    int status;
    waitpid(pid, &status, 0);

    TEST_ASSERT(!WIFSIGNALED(status), "Child not killed by SIGPIPE");
    TEST_ASSERT(WIFEXITED(status) && WEXITSTATUS(status) == 0,
                "Child got EPIPE (signal(SIGPIPE,SIG_IGN) works)");

    /* Test MSG_NOSIGNAL */
    int port2 = TEST_PORT_BASE + 1;
    int srv_fd2 = make_server(port2);
    TEST_ASSERT(srv_fd2 >= 0, "Create test server for MSG_NOSIGNAL");

    pid = fork();
    if (pid == 0) {
        close(srv_fd);
        close(srv_fd2);
        signal(SIGPIPE, SIG_DFL);  /* Default handler (would kill) */

        int fd = make_client(port2);
        if (fd < 0) _exit(1);

        usleep(200000);

        char buf[] = "test";
        send(fd, buf, sizeof(buf), MSG_NOSIGNAL);
        usleep(100000);

        errno = 0;
        ssize_t n = send(fd, buf, sizeof(buf), MSG_NOSIGNAL);
        if (n < 0 && errno == EPIPE)
            _exit(0);
        else
            _exit(2);
    }

    cli_fd = accept(srv_fd2, NULL, NULL);
    if (cli_fd >= 0) close(cli_fd);

    waitpid(pid, &status, 0);
    TEST_ASSERT(!WIFSIGNALED(status), "MSG_NOSIGNAL: child not killed");
    TEST_ASSERT(WIFEXITED(status) && WEXITSTATUS(status) == 0,
                "MSG_NOSIGNAL: child got EPIPE correctly");

    close(srv_fd);
    close(srv_fd2);
}

/* ========== Test 3: sendfile ========== */
static void test_sendfile(void)
{
    printf("\n=== Test 3: sendfile Zero-Copy ===\n");

    /* Create a temporary test file */
    const char *test_content = "Hello from sendfile! This is test content for zero-copy.\n";
    const char *tmpfile = "/tmp/ch10_sendfile_test.txt";
    int tfd = open(tmpfile, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    TEST_ASSERT(tfd >= 0, "Create temporary test file");
    write(tfd, test_content, strlen(test_content));
    close(tfd);

    int port = TEST_PORT_BASE + 2;
    int srv_fd = make_server(port);
    TEST_ASSERT(srv_fd >= 0, "Create server for sendfile test");

    pid_t pid = fork();
    if (pid == 0) {
        /* Child: server - accept, sendfile the test file */
        int cli = accept(srv_fd, NULL, NULL);
        if (cli < 0) _exit(1);

        int ffd = open(tmpfile, O_RDONLY);
        if (ffd < 0) _exit(1);

        struct stat st;
        fstat(ffd, &st);

        off_t offset = 0;
        ssize_t sent = sendfile(cli, ffd, &offset, (size_t)st.st_size);

        close(ffd);
        close(cli);
        close(srv_fd);
        _exit(sent == st.st_size ? 0 : 1);
    }

    close(srv_fd);

    /* Parent: client - connect and receive */
    usleep(100000);
    int cli_fd = make_client(port);
    TEST_ASSERT(cli_fd >= 0, "Connect to sendfile server");

    char buf[4096];
    ssize_t total = 0;
    ssize_t n;
    while ((n = recv(cli_fd, buf + total, sizeof(buf) - (size_t)total - 1, 0)) > 0) {
        total += n;
    }
    buf[total] = '\0';
    close(cli_fd);

    int status;
    waitpid(pid, &status, 0);

    TEST_ASSERT(WIFEXITED(status) && WEXITSTATUS(status) == 0,
                "sendfile server completed successfully");
    TEST_ASSERT((size_t)total == strlen(test_content),
                "Received correct number of bytes via sendfile");
    TEST_ASSERT(strcmp(buf, test_content) == 0,
                "Received content matches original file");

    unlink(tmpfile);
}

/* ========== Test 4: readv/writev ========== */

/* Simple protocol header for writev test */
struct test_header {
    uint32_t magic;
    uint32_t body_len;
} __attribute__((packed));

#define TEST_MAGIC 0xCAFEBABE

static void test_readv_writev(void)
{
    printf("\n=== Test 4: readv/writev Scatter-Gather I/O ===\n");

    int port = TEST_PORT_BASE + 3;
    int srv_fd = make_server(port);
    TEST_ASSERT(srv_fd >= 0, "Create server for readv/writev test");

    const char *body_text = "This body was sent with writev!";
    size_t body_len = strlen(body_text);

    pid_t pid = fork();
    if (pid == 0) {
        /* Child: server - accept, read with readv */
        int cli = accept(srv_fd, NULL, NULL);
        if (cli < 0) _exit(1);

        /* Use readv to read header and body */
        struct test_header hdr;
        char body[256];
        struct iovec iov[2];
        iov[0].iov_base = &hdr;
        iov[0].iov_len = sizeof(hdr);
        iov[1].iov_base = body;
        iov[1].iov_len = sizeof(body) - 1;

        ssize_t nr = readv(cli, iov, 2);
        if (nr < (ssize_t)sizeof(hdr)) _exit(1);

        uint32_t magic = ntohl(hdr.magic);
        uint32_t blen = ntohl(hdr.body_len);
        size_t body_received = (size_t)nr - sizeof(hdr);
        body[body_received] = '\0';

        /* Validate and echo back using writev */
        if (magic != TEST_MAGIC) _exit(2);
        if (blen != body_len) _exit(3);

        /* Echo: send back the body with a new header */
        struct test_header resp_hdr;
        resp_hdr.magic = htonl(TEST_MAGIC);
        resp_hdr.body_len = htonl((uint32_t)body_received);

        struct iovec wiov[2];
        wiov[0].iov_base = &resp_hdr;
        wiov[0].iov_len = sizeof(resp_hdr);
        wiov[1].iov_base = body;
        wiov[1].iov_len = body_received;

        writev(cli, wiov, 2);

        close(cli);
        close(srv_fd);
        _exit(0);
    }

    close(srv_fd);

    /* Parent: client - connect, send with writev, receive with readv */
    usleep(100000);
    int cli_fd = make_client(port);
    TEST_ASSERT(cli_fd >= 0, "Connect to readv/writev server");

    /* Send header + body using writev */
    struct test_header hdr;
    hdr.magic = htonl(TEST_MAGIC);
    hdr.body_len = htonl((uint32_t)body_len);

    struct iovec iov[2];
    iov[0].iov_base = &hdr;
    iov[0].iov_len = sizeof(hdr);
    iov[1].iov_base = (void *)body_text;
    iov[1].iov_len = body_len;

    ssize_t nw = writev(cli_fd, iov, 2);
    TEST_ASSERT(nw == (ssize_t)(sizeof(hdr) + body_len),
                "writev sent header + body correctly");

    /* Receive echo using readv */
    struct test_header resp_hdr;
    char resp_body[256];
    struct iovec riov[2];
    riov[0].iov_base = &resp_hdr;
    riov[0].iov_len = sizeof(resp_hdr);
    riov[1].iov_base = resp_body;
    riov[1].iov_len = sizeof(resp_body) - 1;

    ssize_t nr = readv(cli_fd, riov, 2);
    TEST_ASSERT(nr > (ssize_t)sizeof(resp_hdr), "readv received response");

    size_t resp_body_len = (size_t)nr - sizeof(resp_hdr);
    resp_body[resp_body_len] = '\0';

    TEST_ASSERT(ntohl(resp_hdr.magic) == TEST_MAGIC,
                "readv: response magic number correct");
    TEST_ASSERT(ntohl(resp_hdr.body_len) == body_len,
                "readv: response body length correct");
    TEST_ASSERT(strcmp(resp_body, body_text) == 0,
                "readv: response body content matches");

    close(cli_fd);

    int status;
    waitpid(pid, &status, 0);
    TEST_ASSERT(WIFEXITED(status) && WEXITSTATUS(status) == 0,
                "readv/writev server completed successfully");
}

/* ========== Test 5: writev with pipe (basic scatter/gather) ========== */
static void test_pipe_writev(void)
{
    printf("\n=== Test 5: Pipe writev/readv ===\n");

    int pipefd[2];
    int rc = pipe(pipefd);
    TEST_ASSERT(rc == 0, "Create pipe");

    /* Write three separate buffers with writev */
    const char *part1 = "AAA";
    const char *part2 = "BBBBB";
    const char *part3 = "CC";
    size_t total_len = strlen(part1) + strlen(part2) + strlen(part3);

    struct iovec wiov[3];
    wiov[0].iov_base = (void *)part1;
    wiov[0].iov_len = strlen(part1);
    wiov[1].iov_base = (void *)part2;
    wiov[1].iov_len = strlen(part2);
    wiov[2].iov_base = (void *)part3;
    wiov[2].iov_len = strlen(part3);

    ssize_t nw = writev(pipefd[1], wiov, 3);
    TEST_ASSERT((size_t)nw == total_len, "writev wrote all 3 buffers to pipe");

    /* Read into scattered buffers with readv */
    char buf_a[3], buf_b[5], buf_c[2];
    struct iovec riov[3];
    riov[0].iov_base = buf_a;
    riov[0].iov_len = 3;
    riov[1].iov_base = buf_b;
    riov[1].iov_len = 5;
    riov[2].iov_base = buf_c;
    riov[2].iov_len = 2;

    ssize_t nr = readv(pipefd[0], riov, 3);
    TEST_ASSERT((size_t)nr == total_len, "readv read all data from pipe");

    TEST_ASSERT(memcmp(buf_a, "AAA", 3) == 0, "readv buf_a == 'AAA'");
    TEST_ASSERT(memcmp(buf_b, "BBBBB", 5) == 0, "readv buf_b == 'BBBBB'");
    TEST_ASSERT(memcmp(buf_c, "CC", 2) == 0, "readv buf_c == 'CC'");

    close(pipefd[0]);
    close(pipefd[1]);
}

/* ========== Test 6: getsockname/getpeername ========== */
static void test_sockname_peername(void)
{
    printf("\n=== Test 6: getsockname/getpeername ===\n");

    int port = TEST_PORT_BASE + 4;
    int srv_fd = make_server(port);
    TEST_ASSERT(srv_fd >= 0, "Create server for sockname test");

    pid_t pid = fork();
    if (pid == 0) {
        /* Child: server accepts */
        int cli = accept(srv_fd, NULL, NULL);
        if (cli >= 0) {
            usleep(200000);
            close(cli);
        }
        close(srv_fd);
        _exit(0);
    }

    close(srv_fd);
    usleep(100000);

    int cli_fd = make_client(port);
    TEST_ASSERT(cli_fd >= 0, "Connect for sockname test");

    /* Test getsockname */
    struct sockaddr_in local;
    socklen_t len = sizeof(local);
    int rc = getsockname(cli_fd, (struct sockaddr *)&local, &len);
    TEST_ASSERT(rc == 0, "getsockname() succeeded");
    TEST_ASSERT(ntohs(local.sin_port) > 0, "getsockname: local port > 0");
    TEST_ASSERT(local.sin_addr.s_addr == htonl(INADDR_LOOPBACK),
                "getsockname: local addr is 127.0.0.1");

    /* Test getpeername */
    struct sockaddr_in peer;
    len = sizeof(peer);
    rc = getpeername(cli_fd, (struct sockaddr *)&peer, &len);
    TEST_ASSERT(rc == 0, "getpeername() succeeded");
    TEST_ASSERT(ntohs(peer.sin_port) == port, "getpeername: peer port matches");
    TEST_ASSERT(peer.sin_addr.s_addr == htonl(INADDR_LOOPBACK),
                "getpeername: peer addr is 127.0.0.1");

    close(cli_fd);

    int status;
    waitpid(pid, &status, 0);
}

int main(void)
{
    printf("=== Chapter 10: Advanced Topics - Automated Tests ===\n");
    printf("=========================================================\n");

    signal(SIGPIPE, SIG_IGN);

    test_socket_options();
    test_sigpipe();
    test_sendfile();
    test_readv_writev();
    test_pipe_writev();
    test_sockname_peername();

    printf("\n=========================================================\n");
    printf("Results: %d tests run, %d passed, %d failed\n",
           tests_run, tests_passed, tests_failed);

    if (tests_failed == 0) {
        printf("ALL TESTS PASSED\n");
    } else {
        printf("SOME TESTS FAILED\n");
    }
    printf("=========================================================\n");

    return tests_failed > 0 ? 1 : 0;
}
