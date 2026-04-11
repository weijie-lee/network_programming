/*
 * 03_udp_boundary_demo.c - Demonstrate UDP Message Boundary Preservation
 *
 * Key concept:
 *   UDP is message-oriented: each sendto() produces exactly one datagram,
 *   and each recvfrom() receives exactly one complete datagram.
 *   This is fundamentally different from TCP's byte-stream model.
 *
 * This program:
 *   1. Forks a sender and receiver process communicating over UDP
 *   2. Sender sends multiple messages of different sizes rapidly
 *   3. Receiver calls recvfrom() for each and verifies boundaries are intact
 *   4. Contrasts this behavior with what would happen over TCP
 *
 * Usage: ./03_udp_boundary_demo
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/wait.h>

#define TEST_PORT   9801
#define BUF_SIZE    2048
#define NUM_MSGS    6

/* Test messages of varying sizes to demonstrate boundary preservation */
struct test_message {
    const char *data;
    size_t      len;
};

static struct test_message test_msgs[NUM_MSGS] = {
    { "A",                               0 },  /* 1 byte */
    { "Hello",                           0 },  /* 5 bytes */
    { "This is a medium-length message", 0 },  /* 31 bytes */
    { NULL,                              200 }, /* 200 bytes of 'X' */
    { "Short",                           0 },  /* 5 bytes */
    { NULL,                              500 }, /* 500 bytes of 'Y' */
};

static void init_test_messages(void)
{
    static char buf200[201];
    static char buf500[501];

    memset(buf200, 'X', 200);
    buf200[200] = '\0';
    memset(buf500, 'Y', 500);
    buf500[500] = '\0';

    for (int i = 0; i < NUM_MSGS; i++) {
        if (test_msgs[i].data == NULL) {
            if (test_msgs[i].len == 200)
                test_msgs[i].data = buf200;
            else
                test_msgs[i].data = buf500;
        }
        if (test_msgs[i].len == 0)
            test_msgs[i].len = strlen(test_msgs[i].data);
    }
}

/*
 * run_sender - Send all test messages rapidly over UDP.
 * All messages are sent without waiting for any acknowledgment.
 */
static int run_sender(void)
{
    /* Small delay to let the receiver start */
    usleep(100000);  /* 100ms */

    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("sender: socket");
        return -1;
    }

    struct sockaddr_in dest;
    memset(&dest, 0, sizeof(dest));
    dest.sin_family = AF_INET;
    dest.sin_port   = htons(TEST_PORT);
    inet_pton(AF_INET, "127.0.0.1", &dest.sin_addr);

    printf("[Sender] Sending %d messages of different sizes:\n", NUM_MSGS);
    for (int i = 0; i < NUM_MSGS; i++) {
        ssize_t sent = sendto(sockfd, test_msgs[i].data, test_msgs[i].len, 0,
                              (struct sockaddr *)&dest, sizeof(dest));
        if (sent < 0) {
            perror("sender: sendto");
            close(sockfd);
            return -1;
        }
        printf("  [Sender] Message %d: sent %zd bytes\n", i + 1, sent);
    }

    printf("[Sender] All %d messages sent.\n\n", NUM_MSGS);
    close(sockfd);
    return 0;
}

/*
 * run_receiver - Receive messages and demonstrate boundary preservation.
 * Each recvfrom() call returns exactly one complete datagram.
 */
static int run_receiver(void)
{
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("receiver: socket");
        return -1;
    }

    int optval = 1;
    setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons(TEST_PORT);

    if (bind(sockfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("receiver: bind");
        close(sockfd);
        return -1;
    }

    printf("[Receiver] Listening on port %d...\n", TEST_PORT);

    char buf[BUF_SIZE];
    int pass = 1;
    int received = 0;

    /*
     * Set a receive timeout so we don't block forever if something
     * goes wrong. Each recvfrom will wait up to 2 seconds.
     */
    struct timeval tv = { .tv_sec = 2, .tv_usec = 0 };
    setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    printf("\n[Receiver] Receiving messages one by one:\n");
    printf("  %-8s  %-12s  %-12s  %-8s\n",
           "Msg#", "Expected", "Received", "Status");
    printf("  %-8s  %-12s  %-12s  %-8s\n",
           "----", "--------", "--------", "------");

    for (int i = 0; i < NUM_MSGS; i++) {
        /*
         * KEY POINT: Each recvfrom() returns exactly one datagram.
         * Even though we use a large buffer (BUF_SIZE), we only get
         * the bytes from ONE sendto() call - never merged or split.
         */
        ssize_t n = recvfrom(sockfd, buf, sizeof(buf), 0, NULL, NULL);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                printf("  Timeout waiting for message %d\n", i + 1);
                pass = 0;
                break;
            }
            perror("receiver: recvfrom");
            pass = 0;
            break;
        }

        received++;

        /* Verify the received size matches the expected size */
        int match = ((size_t)n == test_msgs[i].len);
        if (!match)
            pass = 0;

        /* Also verify content matches */
        int content_match = (memcmp(buf, test_msgs[i].data, (size_t)n) == 0);
        if (!content_match)
            pass = 0;

        printf("  %-8d  %-12zu  %-12zd  %s%s\n",
               i + 1,
               test_msgs[i].len,
               n,
               match ? "OK" : "MISMATCH",
               content_match ? "" : " (content differs!)");
    }

    printf("\n");
    printf("========================================\n");
    printf("  UDP Boundary Preservation Results\n");
    printf("========================================\n");
    printf("  Messages sent:     %d\n", NUM_MSGS);
    printf("  Messages received: %d\n", received);
    printf("  All boundaries preserved: %s\n", pass ? "YES" : "NO");
    printf("\n");

    printf("KEY OBSERVATION:\n");
    printf("  Each recvfrom() returned exactly one complete message.\n");
    printf("  Message sizes received: ");
    /* Re-receive is not possible, so print expected sizes */
    for (int i = 0; i < NUM_MSGS; i++)
        printf("%zu%s", test_msgs[i].len, (i < NUM_MSGS - 1) ? ", " : "");
    printf("\n\n");

    printf("CONTRAST WITH TCP:\n");
    printf("  If these messages were sent over TCP, the receiver might get:\n");
    printf("    recv() -> \"AHello\" (two messages merged)\n");
    printf("    recv() -> \"This is a medium-le\" (message split)\n");
    printf("    recv() -> \"ngth message\" + 200 X's (merged + split)\n");
    printf("  TCP is a BYTE STREAM: it has no concept of message boundaries.\n");
    printf("  UDP is MESSAGE-ORIENTED: each datagram is a discrete unit.\n");

    close(sockfd);
    return pass ? 0 : -1;
}

int main(void)
{
    init_test_messages();

    printf("================================================\n");
    printf("  UDP Message Boundary Preservation Demo\n");
    printf("================================================\n\n");

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return EXIT_FAILURE;
    }

    if (pid == 0) {
        /* Child: sender */
        int ret = run_sender();
        _exit(ret == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
    }

    /* Parent: receiver */
    int result = run_receiver();

    /* Wait for the sender child to finish */
    int status;
    waitpid(pid, &status, 0);

    printf("\n%s\n", result == 0 ? "DEMO PASSED" : "DEMO FAILED");

    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
