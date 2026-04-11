/*
 * 04_readv_writev_demo.c - Scatter/Gather I/O demonstration
 *
 * Demonstrates:
 * 1. writev: send a header + body in one syscall
 * 2. readv: read into multiple buffers in one syscall
 * 3. Compare with separate read/write calls
 *
 * Usage: ./04_readv_writev_demo
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <sys/uio.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define PORT_WRITEV 19300
#define PORT_SEPARATE 19301

/* Simple protocol header */
struct proto_header {
    uint32_t magic;      /* Magic number for validation */
    uint32_t body_len;   /* Length of body data */
    uint16_t msg_type;   /* Message type */
    uint16_t reserved;   /* Padding */
} __attribute__((packed));

#define MAGIC_NUMBER 0xDEADBEEF

/* Helper: create server socket */
static int create_server(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { perror("socket"); return -1; }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind"); close(fd); return -1;
    }
    if (listen(fd, 5) < 0) {
        perror("listen"); close(fd); return -1;
    }
    return fd;
}

/* Helper: connect to server */
static int connect_to(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { perror("socket"); return -1; }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect"); close(fd); return -1;
    }
    return fd;
}

/* Get current time in microseconds */
static long long now_usec(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000000LL + tv.tv_usec;
}

/* ========== Test 1: writev/readv ========== */

/*
 * Send header + body using writev (single syscall)
 */
static ssize_t send_with_writev(int fd, uint16_t msg_type,
                                 const void *body, size_t body_len)
{
    struct proto_header hdr;
    hdr.magic = htonl(MAGIC_NUMBER);
    hdr.body_len = htonl((uint32_t)body_len);
    hdr.msg_type = htons(msg_type);
    hdr.reserved = 0;

    struct iovec iov[2];
    iov[0].iov_base = &hdr;
    iov[0].iov_len = sizeof(hdr);
    iov[1].iov_base = (void *)body;
    iov[1].iov_len = body_len;

    return writev(fd, iov, 2);
}

/*
 * Receive header + body using readv (single syscall)
 * Returns body_len on success, -1 on error
 */
static ssize_t recv_with_readv(int fd, uint16_t *msg_type,
                                void *body, size_t body_max)
{
    struct proto_header hdr;

    struct iovec iov[2];
    iov[0].iov_base = &hdr;
    iov[0].iov_len = sizeof(hdr);
    iov[1].iov_base = body;
    iov[1].iov_len = body_max;

    ssize_t total = readv(fd, iov, 2);
    if (total <= 0) return total;

    if ((size_t)total < sizeof(hdr)) {
        fprintf(stderr, "Short read: got %zd, need at least %zu\n",
                total, sizeof(hdr));
        return -1;
    }

    /* Validate header */
    if (ntohl(hdr.magic) != MAGIC_NUMBER) {
        fprintf(stderr, "Bad magic: 0x%08x\n", ntohl(hdr.magic));
        return -1;
    }

    uint32_t body_len = ntohl(hdr.body_len);
    *msg_type = ntohs(hdr.msg_type);

    /* Check if we received the full body */
    size_t body_received = (size_t)total - sizeof(hdr);
    if (body_received < body_len) {
        /* Read remaining body data */
        size_t remaining = body_len - body_received;
        ssize_t n = recv(fd, (char *)body + body_received, remaining, MSG_WAITALL);
        if (n < 0) return -1;
        body_received += (size_t)n;
    }

    return (ssize_t)body_received;
}

/* Server side for writev test */
static void writev_server(void)
{
    int srv_fd = create_server(PORT_WRITEV);
    if (srv_fd < 0) return;

    int cli_fd = accept(srv_fd, NULL, NULL);
    if (cli_fd < 0) { perror("accept"); close(srv_fd); return; }

    /* Read with readv */
    char body[4096];
    uint16_t msg_type;
    ssize_t body_len = recv_with_readv(cli_fd, &msg_type, body, sizeof(body) - 1);
    if (body_len > 0) {
        body[body_len] = '\0';
        printf("  [readv Server] Received msg_type=%u, body(%zd bytes): \"%s\"\n",
               msg_type, body_len, body);

        /* Echo back with writev */
        send_with_writev(cli_fd, msg_type + 100, body, (size_t)body_len);
    }

    close(cli_fd);
    close(srv_fd);
}

/* Client side for writev test */
static void writev_client(void)
{
    int fd = connect_to(PORT_WRITEV);
    if (fd < 0) return;

    const char *message = "Hello from writev! This is the body data.";
    printf("  [writev Client] Sending header + body with writev()\n");

    long long start = now_usec();
    ssize_t n = send_with_writev(fd, 42, message, strlen(message));
    long long elapsed = now_usec() - start;

    printf("  [writev Client] writev() sent %zd bytes in %lld usec\n", n, elapsed);

    /* Receive echo */
    char body[4096];
    uint16_t msg_type;
    ssize_t body_len = recv_with_readv(fd, &msg_type, body, sizeof(body) - 1);
    if (body_len > 0) {
        body[body_len] = '\0';
        printf("  [writev Client] Echo: msg_type=%u, body: \"%s\"\n",
               msg_type, body);
    }

    close(fd);
}

/* ========== Test 2: Separate write/read ========== */

/*
 * Send header then body using two separate write calls
 */
static ssize_t send_separate(int fd, uint16_t msg_type,
                              const void *body, size_t body_len)
{
    struct proto_header hdr;
    hdr.magic = htonl(MAGIC_NUMBER);
    hdr.body_len = htonl((uint32_t)body_len);
    hdr.msg_type = htons(msg_type);
    hdr.reserved = 0;

    ssize_t n1 = write(fd, &hdr, sizeof(hdr));
    if (n1 < 0) return -1;

    ssize_t n2 = write(fd, body, body_len);
    if (n2 < 0) return -1;

    return n1 + n2;
}

/*
 * Receive header then body using two separate read calls
 */
static ssize_t recv_separate(int fd, uint16_t *msg_type,
                              void *body, size_t body_max)
{
    struct proto_header hdr;

    /* Read header first */
    ssize_t n = recv(fd, &hdr, sizeof(hdr), MSG_WAITALL);
    if (n <= 0) return n;
    if ((size_t)n < sizeof(hdr)) return -1;

    if (ntohl(hdr.magic) != MAGIC_NUMBER) return -1;

    uint32_t body_len = ntohl(hdr.body_len);
    *msg_type = ntohs(hdr.msg_type);

    if (body_len > body_max) body_len = (uint32_t)body_max;

    /* Read body separately */
    n = recv(fd, body, body_len, MSG_WAITALL);
    if (n < 0) return -1;

    return n;
}

/* Server side for separate read/write test */
static void separate_server(void)
{
    int srv_fd = create_server(PORT_SEPARATE);
    if (srv_fd < 0) return;

    int cli_fd = accept(srv_fd, NULL, NULL);
    if (cli_fd < 0) { perror("accept"); close(srv_fd); return; }

    char body[4096];
    uint16_t msg_type;
    ssize_t body_len = recv_separate(cli_fd, &msg_type, body, sizeof(body) - 1);
    if (body_len > 0) {
        body[body_len] = '\0';
        printf("  [separate Server] Received msg_type=%u, body(%zd bytes): \"%s\"\n",
               msg_type, body_len, body);

        send_separate(cli_fd, msg_type + 100, body, (size_t)body_len);
    }

    close(cli_fd);
    close(srv_fd);
}

/* Client side for separate read/write test */
static void separate_client(void)
{
    int fd = connect_to(PORT_SEPARATE);
    if (fd < 0) return;

    const char *message = "Hello from separate writes! This is the body data.";
    printf("  [separate Client] Sending header + body with 2 write() calls\n");

    long long start = now_usec();
    ssize_t n = send_separate(fd, 42, message, strlen(message));
    long long elapsed = now_usec() - start;

    printf("  [separate Client] 2x write() sent %zd bytes in %lld usec\n", n, elapsed);

    char body[4096];
    uint16_t msg_type;
    ssize_t body_len = recv_separate(fd, &msg_type, body, sizeof(body) - 1);
    if (body_len > 0) {
        body[body_len] = '\0';
        printf("  [separate Client] Echo: msg_type=%u, body: \"%s\"\n",
               msg_type, body);
    }

    close(fd);
}

/* ========== Test 3: writev with many buffers ========== */

static void test_multi_buffer_writev(void)
{
    printf("\n--- Test 3: Multi-buffer writev (pipe) ---\n");

    int pipefd[2];
    if (pipe(pipefd) < 0) {
        perror("pipe");
        return;
    }

    /* Prepare 5 scattered buffers */
    const char *parts[] = {
        "Part-1: ",
        "This is ",
        "a message ",
        "split across ",
        "five buffers!"
    };
    int nparts = 5;

    struct iovec iov[5];
    size_t total_len = 0;
    for (int i = 0; i < nparts; i++) {
        iov[i].iov_base = (void *)parts[i];
        iov[i].iov_len = strlen(parts[i]);
        total_len += iov[i].iov_len;
    }

    /* Write all 5 parts in one syscall */
    ssize_t nw = writev(pipefd[1], iov, nparts);
    printf("  writev sent %zd bytes from %d buffers (total=%zu)\n",
           nw, nparts, total_len);

    /* Read everything into one buffer */
    char combined[512];
    ssize_t nr = read(pipefd[0], combined, sizeof(combined) - 1);
    if (nr > 0) {
        combined[nr] = '\0';
        printf("  Read result: \"%s\"\n", combined);
    }

    /* Now demonstrate readv: write a single chunk, read into scattered buffers */
    const char *full_msg = "AAAA" "BBBBBBBB" "CCCCCCCCCCCCCCCC";
    write(pipefd[1], full_msg, strlen(full_msg));

    char buf_a[4], buf_b[8], buf_c[16];
    struct iovec riov[3];
    riov[0].iov_base = buf_a; riov[0].iov_len = 4;
    riov[1].iov_base = buf_b; riov[1].iov_len = 8;
    riov[2].iov_base = buf_c; riov[2].iov_len = 16;

    nr = readv(pipefd[0], riov, 3);
    printf("  readv read %zd bytes into 3 buffers:\n", nr);
    printf("    buf_a (4 bytes): \"%.4s\"\n", buf_a);
    printf("    buf_b (8 bytes): \"%.8s\"\n", buf_b);
    printf("    buf_c (16 bytes): \"%.16s\"\n", buf_c);

    close(pipefd[0]);
    close(pipefd[1]);
}

int main(void)
{
    printf("=== readv/writev Scatter-Gather I/O Demo ===\n\n");

    signal(SIGPIPE, SIG_IGN);

    /* Test 1: writev/readv over TCP */
    printf("--- Test 1: writev/readv (TCP) ---\n");

    pid_t pid1 = fork();
    if (pid1 == 0) {
        writev_server();
        _exit(0);
    }
    usleep(100000);

    writev_client();
    waitpid(pid1, NULL, 0);

    /* Test 2: Separate write/read over TCP */
    printf("\n--- Test 2: Separate write/read (TCP) ---\n");

    pid_t pid2 = fork();
    if (pid2 == 0) {
        separate_server();
        _exit(0);
    }
    usleep(100000);

    separate_client();
    waitpid(pid2, NULL, 0);

    /* Test 3: Multi-buffer writev with pipe */
    test_multi_buffer_writev();

    printf("\n=== Summary ===\n");
    printf("writev advantages:\n");
    printf("  1. Atomic: header+body sent in one syscall (no interleaving)\n");
    printf("  2. Fewer syscalls: one writev vs two writes\n");
    printf("  3. No copy: no need to concatenate into a single buffer\n");
    printf("  4. Nagle-friendly: all data submitted at once\n");

    return 0;
}
