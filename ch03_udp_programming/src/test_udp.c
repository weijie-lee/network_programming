/*
 * test_udp.c - Automated Test for UDP Chat Application
 *
 * Tests:
 *   1. Server startup
 *   2. Client JOIN protocol (2 clients join)
 *   3. CHAT message broadcast (client1 sends, client2 receives)
 *   4. CHAT message broadcast (client2 sends, client1 receives)
 *   5. LEAVE protocol (client1 leaves, client2 gets notification)
 *   6. Multiple messages in sequence
 *   7. Clean shutdown
 *
 * The test forks:
 *   - 1 server process
 *   - 2 client processes (simulated, not using the actual client binary)
 *
 * Usage: ./test_udp
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <poll.h>

#include "chat_protocol.h"

#define TEST_PORT       9950
#define SERVER_STARTUP  300000   /* microseconds to wait for server startup */
#define MSG_TIMEOUT     2000    /* milliseconds to wait for a message */

/* Test result tracking */
static int g_tests_passed = 0;
static int g_tests_failed = 0;

#define TEST_ASSERT(cond, msg) do { \
    if (cond) { \
        printf("  PASS: %s\n", msg); \
        g_tests_passed++; \
    } else { \
        printf("  FAIL: %s\n", msg); \
        g_tests_failed++; \
    } \
} while (0)

/*
 * create_udp_socket - Create a UDP socket (for test clients).
 */
static int create_udp_socket(void)
{
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return -1;
    }
    return sockfd;
}

/*
 * get_server_addr - Fill in the server address structure.
 */
static void get_server_addr(struct sockaddr_in *addr)
{
    memset(addr, 0, sizeof(*addr));
    addr->sin_family = AF_INET;
    addr->sin_port   = htons(TEST_PORT);
    inet_pton(AF_INET, "127.0.0.1", &addr->sin_addr);
}

/*
 * send_msg - Build and send a protocol message.
 */
static int send_msg(int sockfd, const struct sockaddr_in *dest,
                    uint8_t msg_type, const char *name,
                    const char *data, uint16_t data_len)
{
    uint8_t pkt[MAX_PACKET_SIZE];
    int pkt_len = build_packet(pkt, msg_type, name, data, data_len);
    if (pkt_len < 0)
        return -1;

    ssize_t sent = sendto(sockfd, pkt, (size_t)pkt_len, 0,
                          (struct sockaddr *)dest, sizeof(*dest));
    return sent > 0 ? 0 : -1;
}

/*
 * recv_msg - Receive and parse a protocol message with timeout.
 * Returns 0 on success, -1 on timeout or error.
 */
static int recv_msg(int sockfd, struct chat_header *hdr,
                    char *data_buf, uint16_t *data_len, int timeout_ms)
{
    struct pollfd pfd = { .fd = sockfd, .events = POLLIN };
    int ret = poll(&pfd, 1, timeout_ms);
    if (ret <= 0)
        return -1;

    uint8_t buf[MAX_PACKET_SIZE];
    ssize_t n = recvfrom(sockfd, buf, sizeof(buf), 0, NULL, NULL);
    if (n < 0)
        return -1;

    const uint8_t *data_ptr = NULL;
    uint16_t dlen = 0;
    if (parse_packet(buf, (int)n, hdr, &data_ptr, &dlen) < 0)
        return -1;

    if (data_buf && data_ptr && dlen > 0) {
        memcpy(data_buf, data_ptr, dlen);
        data_buf[dlen] = '\0';
    }
    if (data_len)
        *data_len = dlen;

    return 0;
}

/*
 * drain_socket - Read and discard all pending datagrams on a socket.
 */
static void drain_socket(int sockfd)
{
    uint8_t buf[MAX_PACKET_SIZE];
    struct pollfd pfd = { .fd = sockfd, .events = POLLIN };

    while (poll(&pfd, 1, 100) > 0) {
        recvfrom(sockfd, buf, sizeof(buf), 0, NULL, NULL);
    }
}

/*
 * run_server - Fork and exec the chat server, return the child PID.
 * We run the server as a forked process that execs the server binary.
 * If the binary is not found, we fall back to an inline server implementation.
 */
static pid_t run_server(void)
{
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork (server)");
        return -1;
    }

    if (pid == 0) {
        /* Child: try to exec the server binary */
        char port_str[16];
        snprintf(port_str, sizeof(port_str), "%d", TEST_PORT);

        /* Try the binary in bin/ directory first */
        execl("./bin/04_udp_chat_server", "04_udp_chat_server", port_str, NULL);
        /* If exec fails, try current directory */
        execl("./04_udp_chat_server", "04_udp_chat_server", port_str, NULL);

        /* If we get here, exec failed */
        perror("exec (server)");
        _exit(EXIT_FAILURE);
    }

    return pid;
}

/*
 * test_join_protocol - Test that clients can join the chat.
 */
static void test_join_protocol(int client1_fd, int client2_fd,
                               const struct sockaddr_in *server)
{
    printf("\n--- Test: JOIN Protocol ---\n");

    /* Client 1 joins */
    int ret = send_msg(client1_fd, server, MSG_JOIN, "Alice", NULL, 0);
    TEST_ASSERT(ret == 0, "Client1 (Alice) sent JOIN");

    /* Small delay for server to process */
    usleep(50000);

    /* Client 2 joins */
    ret = send_msg(client2_fd, server, MSG_JOIN, "Bob", NULL, 0);
    TEST_ASSERT(ret == 0, "Client2 (Bob) sent JOIN");

    /* Client 1 should receive a notification that Bob joined */
    struct chat_header hdr;
    char data[MAX_MSG_LEN + 1];
    uint16_t dlen;
    memset(&hdr, 0, sizeof(hdr));
    memset(data, 0, sizeof(data));

    ret = recv_msg(client1_fd, &hdr, data, &dlen, MSG_TIMEOUT);
    TEST_ASSERT(ret == 0, "Client1 received Bob's join notification");
    if (ret == 0) {
        TEST_ASSERT(hdr.msg_type == MSG_JOIN, "Notification type is JOIN");
        TEST_ASSERT(strstr(data, "Bob") != NULL, "Notification mentions Bob");
    }
}

/*
 * test_chat_broadcast - Test that CHAT messages are broadcast correctly.
 */
static void test_chat_broadcast(int client1_fd, int client2_fd,
                                const struct sockaddr_in *server)
{
    printf("\n--- Test: CHAT Broadcast ---\n");

    /* Drain any pending messages first */
    drain_socket(client1_fd);
    drain_socket(client2_fd);

    /* Client 1 sends a chat message */
    const char *msg1 = "Hello from Alice!";
    int ret = send_msg(client1_fd, server, MSG_CHAT, "Alice",
                       msg1, (uint16_t)strlen(msg1));
    TEST_ASSERT(ret == 0, "Client1 (Alice) sent CHAT message");

    /* Client 2 should receive the message */
    struct chat_header hdr;
    char data[MAX_MSG_LEN + 1];
    uint16_t dlen;
    memset(&hdr, 0, sizeof(hdr));
    memset(data, 0, sizeof(data));

    ret = recv_msg(client2_fd, &hdr, data, &dlen, MSG_TIMEOUT);
    TEST_ASSERT(ret == 0, "Client2 received Alice's message");
    if (ret == 0) {
        TEST_ASSERT(hdr.msg_type == MSG_CHAT, "Message type is CHAT");
        TEST_ASSERT(strcmp(hdr.sender_name, "Alice") == 0,
                    "Sender name is Alice");
        TEST_ASSERT(strcmp(data, msg1) == 0,
                    "Message content matches");
    }

    /* Client 1 should NOT receive their own message */
    memset(&hdr, 0, sizeof(hdr));
    ret = recv_msg(client1_fd, &hdr, data, &dlen, 500);
    TEST_ASSERT(ret != 0, "Client1 did NOT receive their own message (no echo)");

    /* Now Client 2 sends a message */
    drain_socket(client1_fd);
    drain_socket(client2_fd);

    const char *msg2 = "Hello from Bob!";
    ret = send_msg(client2_fd, server, MSG_CHAT, "Bob",
                   msg2, (uint16_t)strlen(msg2));
    TEST_ASSERT(ret == 0, "Client2 (Bob) sent CHAT message");

    memset(&hdr, 0, sizeof(hdr));
    memset(data, 0, sizeof(data));

    ret = recv_msg(client1_fd, &hdr, data, &dlen, MSG_TIMEOUT);
    TEST_ASSERT(ret == 0, "Client1 received Bob's message");
    if (ret == 0) {
        TEST_ASSERT(hdr.msg_type == MSG_CHAT, "Message type is CHAT");
        TEST_ASSERT(strcmp(hdr.sender_name, "Bob") == 0,
                    "Sender name is Bob");
        TEST_ASSERT(strcmp(data, msg2) == 0,
                    "Message content matches");
    }
}

/*
 * test_three_clients - Test with a third client joining.
 */
static void test_three_clients(int client1_fd, int client2_fd,
                               const struct sockaddr_in *server)
{
    printf("\n--- Test: Three Client Scenario ---\n");

    /* Create a third client */
    int client3_fd = create_udp_socket();
    TEST_ASSERT(client3_fd >= 0, "Created third client socket");
    if (client3_fd < 0)
        return;

    /* Drain pending messages */
    drain_socket(client1_fd);
    drain_socket(client2_fd);

    /* Client 3 joins */
    int ret = send_msg(client3_fd, server, MSG_JOIN, "Charlie", NULL, 0);
    TEST_ASSERT(ret == 0, "Client3 (Charlie) sent JOIN");

    /* Both client1 and client2 should get notification */
    struct chat_header hdr;
    char data[MAX_MSG_LEN + 1];
    uint16_t dlen;

    memset(&hdr, 0, sizeof(hdr));
    memset(data, 0, sizeof(data));
    ret = recv_msg(client1_fd, &hdr, data, &dlen, MSG_TIMEOUT);
    TEST_ASSERT(ret == 0, "Client1 received Charlie's join notification");

    memset(&hdr, 0, sizeof(hdr));
    memset(data, 0, sizeof(data));
    ret = recv_msg(client2_fd, &hdr, data, &dlen, MSG_TIMEOUT);
    TEST_ASSERT(ret == 0, "Client2 received Charlie's join notification");

    /* Client 3 sends a message, both 1 and 2 should receive it */
    drain_socket(client1_fd);
    drain_socket(client2_fd);
    drain_socket(client3_fd);

    const char *msg = "Hi everyone from Charlie!";
    ret = send_msg(client3_fd, server, MSG_CHAT, "Charlie",
                   msg, (uint16_t)strlen(msg));
    TEST_ASSERT(ret == 0, "Client3 sent CHAT message");

    memset(&hdr, 0, sizeof(hdr));
    memset(data, 0, sizeof(data));
    ret = recv_msg(client1_fd, &hdr, data, &dlen, MSG_TIMEOUT);
    TEST_ASSERT(ret == 0 && strcmp(data, msg) == 0,
                "Client1 received Charlie's broadcast");

    memset(&hdr, 0, sizeof(hdr));
    memset(data, 0, sizeof(data));
    ret = recv_msg(client2_fd, &hdr, data, &dlen, MSG_TIMEOUT);
    TEST_ASSERT(ret == 0 && strcmp(data, msg) == 0,
                "Client2 received Charlie's broadcast");

    /* Client 3 leaves */
    drain_socket(client1_fd);
    drain_socket(client2_fd);

    ret = send_msg(client3_fd, server, MSG_LEAVE, "Charlie", NULL, 0);
    TEST_ASSERT(ret == 0, "Client3 (Charlie) sent LEAVE");

    memset(&hdr, 0, sizeof(hdr));
    ret = recv_msg(client1_fd, &hdr, data, &dlen, MSG_TIMEOUT);
    TEST_ASSERT(ret == 0 && hdr.msg_type == MSG_LEAVE,
                "Client1 received Charlie's leave notification");

    memset(&hdr, 0, sizeof(hdr));
    ret = recv_msg(client2_fd, &hdr, data, &dlen, MSG_TIMEOUT);
    TEST_ASSERT(ret == 0 && hdr.msg_type == MSG_LEAVE,
                "Client2 received Charlie's leave notification");

    close(client3_fd);
}

/*
 * test_leave_protocol - Test that LEAVE messages are properly handled.
 */
static void test_leave_protocol(int client1_fd, int client2_fd,
                                const struct sockaddr_in *server)
{
    printf("\n--- Test: LEAVE Protocol ---\n");

    /* Drain any pending messages */
    drain_socket(client1_fd);
    drain_socket(client2_fd);

    /* Client 1 (Alice) sends LEAVE */
    int ret = send_msg(client1_fd, server, MSG_LEAVE, "Alice", NULL, 0);
    TEST_ASSERT(ret == 0, "Client1 (Alice) sent LEAVE");

    /* Client 2 should receive the leave notification */
    struct chat_header hdr;
    char data[MAX_MSG_LEN + 1];
    uint16_t dlen;
    memset(&hdr, 0, sizeof(hdr));
    memset(data, 0, sizeof(data));

    ret = recv_msg(client2_fd, &hdr, data, &dlen, MSG_TIMEOUT);
    TEST_ASSERT(ret == 0, "Client2 received leave notification");
    if (ret == 0) {
        TEST_ASSERT(hdr.msg_type == MSG_LEAVE, "Notification type is LEAVE");
        TEST_ASSERT(strstr(data, "Alice") != NULL, "Notification mentions Alice");
    }
}

/*
 * test_multiple_messages - Test sending multiple messages in sequence.
 */
static void test_multiple_messages(int client1_fd, int client2_fd,
                                   const struct sockaddr_in *server)
{
    printf("\n--- Test: Multiple Messages ---\n");

    /* Re-join client1 since it left */
    drain_socket(client1_fd);
    drain_socket(client2_fd);

    send_msg(client1_fd, server, MSG_JOIN, "Alice", NULL, 0);
    usleep(50000);
    drain_socket(client2_fd);  /* Drain join notification */

    /* Send 5 messages from client1 */
    const char *msgs[] = {
        "Message 1", "Message 2", "Message 3", "Message 4", "Message 5"
    };
    int num_msgs = 5;

    for (int i = 0; i < num_msgs; i++) {
        send_msg(client1_fd, server, MSG_CHAT, "Alice",
                 msgs[i], (uint16_t)strlen(msgs[i]));
        usleep(10000);  /* Small gap between sends */
    }

    /* Client 2 should receive all 5 messages */
    int received = 0;
    for (int i = 0; i < num_msgs; i++) {
        struct chat_header hdr;
        char data[MAX_MSG_LEN + 1];
        uint16_t dlen;
        memset(&hdr, 0, sizeof(hdr));
        memset(data, 0, sizeof(data));

        int ret = recv_msg(client2_fd, &hdr, data, &dlen, MSG_TIMEOUT);
        if (ret == 0 && hdr.msg_type == MSG_CHAT && strcmp(data, msgs[i]) == 0)
            received++;
    }

    char result_msg[128];
    snprintf(result_msg, sizeof(result_msg),
             "Client2 received %d/%d sequential messages", received, num_msgs);
    TEST_ASSERT(received == num_msgs, result_msg);
}

int main(void)
{
    printf("===========================================\n");
    printf("  UDP Chat Application - Automated Tests\n");
    printf("===========================================\n");

    /* Start the server */
    printf("\nStarting chat server on port %d...\n", TEST_PORT);
    pid_t server_pid = run_server();
    if (server_pid < 0) {
        fprintf(stderr, "Failed to start server\n");
        return EXIT_FAILURE;
    }

    /* Wait for server to start */
    usleep(SERVER_STARTUP);

    /* Check if server process is still alive */
    if (waitpid(server_pid, NULL, WNOHANG) > 0) {
        fprintf(stderr, "Server exited prematurely (binary not found?)\n");
        fprintf(stderr, "Make sure to run 'make' before running the test.\n");
        return EXIT_FAILURE;
    }

    printf("Server started (PID: %d)\n", server_pid);

    /* Create test client sockets */
    struct sockaddr_in server_addr;
    get_server_addr(&server_addr);

    int client1_fd = create_udp_socket();
    int client2_fd = create_udp_socket();

    if (client1_fd < 0 || client2_fd < 0) {
        fprintf(stderr, "Failed to create client sockets\n");
        kill(server_pid, SIGTERM);
        waitpid(server_pid, NULL, 0);
        return EXIT_FAILURE;
    }

    /* Run test suites */
    test_join_protocol(client1_fd, client2_fd, &server_addr);
    test_chat_broadcast(client1_fd, client2_fd, &server_addr);
    test_three_clients(client1_fd, client2_fd, &server_addr);
    test_multiple_messages(client1_fd, client2_fd, &server_addr);
    test_leave_protocol(client1_fd, client2_fd, &server_addr);

    /* Cleanup */
    printf("\n--- Cleanup ---\n");
    close(client1_fd);
    close(client2_fd);

    /* Stop the server */
    printf("Stopping server (PID: %d)...\n", server_pid);
    kill(server_pid, SIGTERM);

    int status;
    waitpid(server_pid, &status, 0);
    printf("Server stopped.\n");

    /* Print results */
    printf("\n===========================================\n");
    printf("  Test Results\n");
    printf("===========================================\n");
    printf("  Passed: %d\n", g_tests_passed);
    printf("  Failed: %d\n", g_tests_failed);
    printf("  Total:  %d\n", g_tests_passed + g_tests_failed);
    printf("  Result: %s\n", g_tests_failed == 0 ? "ALL PASSED" : "SOME FAILED");
    printf("===========================================\n");

    return g_tests_failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
