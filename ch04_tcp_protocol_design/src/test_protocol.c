/*
 * test_protocol.c
 *
 * Automated tests for the length-prefix protocol library.
 *
 * Tests:
 *   1. send_n / recv_n with various sizes (small, medium, large)
 *   2. Protocol framing: send multiple messages, verify each received correctly
 *   3. File transfer: create temp file, transfer via protocol, compare with original
 *   4. Large message: send and receive a message near MAX_PAYLOAD_SIZE
 *
 * The test forks a server and client for each scenario, communicating
 * over a local TCP connection.
 *
 * Usage: ./test_protocol
 */

#include "protocol.h"

#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/*  Helpers                                                            */
/* ------------------------------------------------------------------ */

#define TEST_PORT_BASE 19000

static int passed = 0;
static int failed = 0;

#define ASSERT_MSG(cond, msg)                                          \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "  FAIL: %s (line %d)\n", msg, __LINE__); \
            failed++;                                                  \
            return -1;                                                 \
        }                                                              \
    } while (0)

#define PASS(name)                                \
    do {                                          \
        printf("  PASS: %s\n", name);             \
        passed++;                                 \
    } while (0)

/* Create a listening socket on the given port, return listen_fd */
static int create_listener(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port        = htons((uint16_t)port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    if (listen(fd, 1) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Connect to localhost:port, return fd */
static int connect_to(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port        = htons((uint16_t)port);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* ------------------------------------------------------------------ */
/*  Test 1: send_n / recv_n with various sizes                         */
/* ------------------------------------------------------------------ */
static int test_send_recv_n(void)
{
    printf("\n[Test 1] send_n / recv_n with various sizes\n");

    int port = TEST_PORT_BASE + 1;
    int listen_fd = create_listener(port);
    ASSERT_MSG(listen_fd >= 0, "create listener");

    pid_t pid = fork();
    ASSERT_MSG(pid >= 0, "fork");

    if (pid == 0) {
        /* Child: client - send data of various sizes */
        close(listen_fd);
        usleep(50000); /* small delay for server to accept */

        int fd = connect_to(port);
        if (fd < 0) _exit(1);

        /* Test sizes: 1, 10, 100, 1000, 10000, 50000 */
        int sizes[] = {1, 10, 100, 1000, 10000, 50000};
        int nsizes  = sizeof(sizes) / sizeof(sizes[0]);

        for (int i = 0; i < nsizes; i++) {
            char *buf = malloc((size_t)sizes[i]);
            /* Fill with a pattern */
            for (int j = 0; j < sizes[i]; j++)
                buf[j] = (char)((j + i) % 256);

            ssize_t ret = send_n(fd, buf, (size_t)sizes[i]);
            free(buf);
            if (ret != sizes[i]) _exit(2);
        }

        close(fd);
        _exit(0);
    }

    /* Parent: server - accept and receive */
    int conn_fd = accept(listen_fd, NULL, NULL);
    ASSERT_MSG(conn_fd >= 0, "accept");
    close(listen_fd);

    int sizes[] = {1, 10, 100, 1000, 10000, 50000};
    int nsizes  = sizeof(sizes) / sizeof(sizes[0]);

    for (int i = 0; i < nsizes; i++) {
        char *buf = malloc((size_t)sizes[i]);
        ssize_t ret = recv_n(conn_fd, buf, (size_t)sizes[i]);
        ASSERT_MSG(ret == sizes[i], "recv_n returned wrong size");

        /* Verify pattern */
        int ok = 1;
        for (int j = 0; j < sizes[i]; j++) {
            if (buf[j] != (char)((j + i) % 256)) {
                ok = 0;
                break;
            }
        }
        free(buf);
        ASSERT_MSG(ok, "data pattern mismatch");
    }

    close(conn_fd);

    /* Wait for child */
    int status;
    waitpid(pid, &status, 0);
    ASSERT_MSG(WIFEXITED(status) && WEXITSTATUS(status) == 0,
               "client exited cleanly");

    PASS("send_n/recv_n with sizes 1, 10, 100, 1000, 10000, 50000");
    return 0;
}

/* ------------------------------------------------------------------ */
/*  Test 2: Protocol framing - multiple messages                       */
/* ------------------------------------------------------------------ */
static int test_protocol_framing(void)
{
    printf("\n[Test 2] Protocol framing: send multiple messages\n");

    int port = TEST_PORT_BASE + 2;
    int listen_fd = create_listener(port);
    ASSERT_MSG(listen_fd >= 0, "create listener");

    pid_t pid = fork();
    ASSERT_MSG(pid >= 0, "fork");

    if (pid == 0) {
        /* Child: client - send multiple messages rapidly */
        close(listen_fd);
        usleep(50000);

        int fd = connect_to(port);
        if (fd < 0) _exit(1);

        /* Send 50 messages of varying length */
        for (int i = 0; i < 50; i++) {
            char msg[256];
            int len = snprintf(msg, sizeof(msg), "Message-%03d-padding-%*s",
                               i, i % 20, "x");
            if (send_message(fd, msg, (uint32_t)len) < 0)
                _exit(2);
        }

        close(fd);
        _exit(0);
    }

    /* Parent: server - accept and receive all 50 messages */
    int conn_fd = accept(listen_fd, NULL, NULL);
    ASSERT_MSG(conn_fd >= 0, "accept");
    close(listen_fd);

    char     buf[MAX_PAYLOAD_SIZE];
    uint32_t msg_len;
    int      count = 0;

    while (1) {
        int ret = recv_message(conn_fd, buf, sizeof(buf), &msg_len);
        if (ret == 0) break; /* client disconnected */
        ASSERT_MSG(ret > 0, "recv_message error");

        /* Verify the message content */
        char expected[256];
        int  exp_len = snprintf(expected, sizeof(expected),
                                "Message-%03d-padding-%*s",
                                count, count % 20, "x");

        ASSERT_MSG(msg_len == (uint32_t)exp_len, "message length mismatch");
        ASSERT_MSG(memcmp(buf, expected, msg_len) == 0,
                   "message content mismatch");
        count++;
    }

    close(conn_fd);
    ASSERT_MSG(count == 50, "expected 50 messages");

    int status;
    waitpid(pid, &status, 0);
    ASSERT_MSG(WIFEXITED(status) && WEXITSTATUS(status) == 0,
               "client exited cleanly");

    PASS("50 variable-length messages received with correct boundaries");
    return 0;
}

/* ------------------------------------------------------------------ */
/*  Test 3: File transfer via protocol                                 */
/* ------------------------------------------------------------------ */
static int test_file_transfer(void)
{
    printf("\n[Test 3] File transfer via protocol\n");

    /* Create a temporary source file with random-ish content */
    const char *src_path = "/tmp/test_proto_src.bin";
    const char *dst_path = "/tmp/test_proto_dst.bin";
    const int   file_size = 37777; /* odd size, not aligned to chunk */

    /* Generate file content */
    char *file_data = malloc((size_t)file_size);
    ASSERT_MSG(file_data != NULL, "malloc");
    for (int i = 0; i < file_size; i++)
        file_data[i] = (char)((i * 7 + 13) % 256);

    FILE *fp = fopen(src_path, "wb");
    ASSERT_MSG(fp != NULL, "create source file");
    fwrite(file_data, 1, (size_t)file_size, fp);
    fclose(fp);

    int port = TEST_PORT_BASE + 3;
    int listen_fd = create_listener(port);
    ASSERT_MSG(listen_fd >= 0, "create listener");

    pid_t pid = fork();
    ASSERT_MSG(pid >= 0, "fork");

    if (pid == 0) {
        /* Child: client - send file using protocol */
        close(listen_fd);
        usleep(50000);

        int fd = connect_to(port);
        if (fd < 0) _exit(1);

        /* Send file size first as a uint64_t message */
        uint64_t net_size = (uint64_t)file_size;
        if (send_message(fd, &net_size, sizeof(net_size)) < 0)
            _exit(2);

        /* Send file in chunks */
        int chunk_size = 4096;
        int offset = 0;
        while (offset < file_size) {
            int to_send = file_size - offset;
            if (to_send > chunk_size) to_send = chunk_size;
            if (send_message(fd, file_data + offset, (uint32_t)to_send) < 0)
                _exit(3);
            offset += to_send;
        }

        free(file_data);
        close(fd);
        _exit(0);
    }

    /* Parent: server - receive file via protocol */
    int conn_fd = accept(listen_fd, NULL, NULL);
    ASSERT_MSG(conn_fd >= 0, "accept");
    close(listen_fd);

    /* Receive file size */
    uint64_t recv_size;
    uint32_t msg_len;
    int ret = recv_message(conn_fd, &recv_size, sizeof(recv_size), &msg_len);
    ASSERT_MSG(ret > 0, "receive file size");
    ASSERT_MSG(recv_size == (uint64_t)file_size, "file size mismatch");

    /* Receive file content */
    fp = fopen(dst_path, "wb");
    ASSERT_MSG(fp != NULL, "create dest file");

    char     chunk_buf[MAX_PAYLOAD_SIZE];
    uint32_t chunk_len;
    uint64_t total_recv = 0;

    while (total_recv < recv_size) {
        ret = recv_message(conn_fd, chunk_buf, sizeof(chunk_buf), &chunk_len);
        ASSERT_MSG(ret > 0, "receive file chunk");
        fwrite(chunk_buf, 1, chunk_len, fp);
        total_recv += chunk_len;
    }

    fclose(fp);
    close(conn_fd);

    ASSERT_MSG(total_recv == recv_size, "total bytes mismatch");

    /* Compare files byte by byte */
    fp = fopen(dst_path, "rb");
    ASSERT_MSG(fp != NULL, "open dest for comparison");
    char *recv_data = malloc((size_t)file_size);
    ASSERT_MSG(recv_data != NULL, "malloc for comparison");
    size_t nread = fread(recv_data, 1, (size_t)file_size, fp);
    fclose(fp);
    ASSERT_MSG((int)nread == file_size, "read dest file");
    ASSERT_MSG(memcmp(file_data, recv_data, (size_t)file_size) == 0,
               "file content mismatch");

    free(file_data);
    free(recv_data);
    unlink(src_path);
    unlink(dst_path);

    int status;
    waitpid(pid, &status, 0);
    ASSERT_MSG(WIFEXITED(status) && WEXITSTATUS(status) == 0,
               "client exited cleanly");

    PASS("37777-byte file transferred and verified identical");
    return 0;
}

/* ------------------------------------------------------------------ */
/*  Test 4: Large message near MAX_PAYLOAD_SIZE                        */
/* ------------------------------------------------------------------ */
static int test_large_message(void)
{
    printf("\n[Test 4] Large message near MAX_PAYLOAD_SIZE\n");

    int port = TEST_PORT_BASE + 4;
    int listen_fd = create_listener(port);
    ASSERT_MSG(listen_fd >= 0, "create listener");

    pid_t pid = fork();
    ASSERT_MSG(pid >= 0, "fork");

    uint32_t large_size = MAX_PAYLOAD_SIZE; /* 65535 bytes */

    if (pid == 0) {
        /* Child: client - send one large message */
        close(listen_fd);
        usleep(50000);

        int fd = connect_to(port);
        if (fd < 0) _exit(1);

        char *big = malloc(large_size);
        if (!big) _exit(1);
        for (uint32_t i = 0; i < large_size; i++)
            big[i] = (char)(i % 251); /* prime modulus for variety */

        if (send_message(fd, big, large_size) < 0) {
            free(big);
            _exit(2);
        }

        free(big);
        close(fd);
        _exit(0);
    }

    /* Parent: server */
    int conn_fd = accept(listen_fd, NULL, NULL);
    ASSERT_MSG(conn_fd >= 0, "accept");
    close(listen_fd);

    char    *recv_buf = malloc(MAX_PAYLOAD_SIZE);
    ASSERT_MSG(recv_buf != NULL, "malloc recv buf");
    uint32_t msg_len;

    int ret = recv_message(conn_fd, recv_buf, MAX_PAYLOAD_SIZE, &msg_len);
    ASSERT_MSG(ret > 0, "recv large message");
    ASSERT_MSG(msg_len == large_size, "large message length mismatch");

    /* Verify content */
    int ok = 1;
    for (uint32_t i = 0; i < large_size; i++) {
        if (recv_buf[i] != (char)(i % 251)) {
            ok = 0;
            break;
        }
    }
    ASSERT_MSG(ok, "large message content mismatch");

    free(recv_buf);
    close(conn_fd);

    int status;
    waitpid(pid, &status, 0);
    ASSERT_MSG(WIFEXITED(status) && WEXITSTATUS(status) == 0,
               "client exited cleanly");

    PASS("65535-byte message sent and received correctly");
    return 0;
}

/* ------------------------------------------------------------------ */
/*  Main                                                               */
/* ------------------------------------------------------------------ */
int main(void)
{
    printf("========================================\n");
    printf("  Protocol Library Automated Tests\n");
    printf("========================================\n");

    /* Ignore SIGPIPE so broken pipes return errors instead of signals */
    signal(SIGPIPE, SIG_IGN);

    test_send_recv_n();
    test_protocol_framing();
    test_file_transfer();
    test_large_message();

    printf("\n========================================\n");
    printf("  Results: %d PASSED, %d FAILED\n", passed, failed);
    printf("========================================\n");

    return (failed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
