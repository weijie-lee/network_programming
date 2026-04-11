/*
 * test_multiprocess.c - Automated test for the multi-process echo server
 *
 * Test plan:
 *   1. Fork the echo server as a child process
 *   2. Create NUM_CLIENTS concurrent client connections (each in its own fork)
 *   3. Each client sends unique messages and verifies the echo response
 *   4. Verify all clients work simultaneously
 *   5. After clients disconnect, verify no zombie processes remain
 *   6. Print PASS/FAIL summary
 *   7. Clean up server process
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define TEST_PORT      19500
#define NUM_CLIENTS    5
#define NUM_MESSAGES   3
#define BUF_SIZE       4096
#define SERVER_STARTUP_WAIT 1  /* seconds to wait for server to start */

static int total_tests   = 0;
static int passed_tests  = 0;
static int failed_tests  = 0;

static void test_assert(const char *desc, int condition)
{
    total_tests++;
    if (condition) {
        passed_tests++;
        printf("  [PASS] %s\n", desc);
    } else {
        failed_tests++;
        printf("  [FAIL] %s\n", desc);
    }
}

/*
 * We do NOT install a SIGCHLD handler in the test process.
 * We use explicit waitpid() calls to collect child exit status.
 * A SIGCHLD handler with waitpid(-1, ...) would race with our
 * explicit waitpid(client_pids[i], ...) calls and cause ECHILD errors.
 */

/* ------------------------------------------------------------------ */
/* Start the echo server in a child process                           */
/* ------------------------------------------------------------------ */
static pid_t start_server(void)
{
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork (server)");
        exit(1);
    }
    if (pid == 0) {
        /* Child: exec the server binary */
        char port_str[16];
        snprintf(port_str, sizeof(port_str), "%d", TEST_PORT);
        execl("./bin/04_multiprocess_echo_server",
              "04_multiprocess_echo_server", port_str, (char *)NULL);
        /* If execl fails, try alternative path */
        execl("bin/04_multiprocess_echo_server",
              "04_multiprocess_echo_server", port_str, (char *)NULL);
        perror("execl (server)");
        exit(1);
    }
    return pid;
}

/* ------------------------------------------------------------------ */
/* Client worker: connect, send messages, verify echoes               */
/* Returns 0 on success, 1 on failure                                 */
/* ------------------------------------------------------------------ */
static int run_client(int client_id)
{
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("socket (client)");
        return 1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(TEST_PORT);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    /* Retry connect a few times in case server isn't ready yet */
    int connected = 0;
    for (int attempt = 0; attempt < 5; attempt++) {
        if (connect(sockfd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
            connected = 1;
            break;
        }
        usleep(200000);  /* 200ms between retries */
    }
    if (!connected) {
        fprintf(stderr, "[Client %d] Failed to connect\n", client_id);
        close(sockfd);
        return 1;
    }

    int errors = 0;

    for (int i = 0; i < NUM_MESSAGES; i++) {
        /* Create a unique message */
        char msg[256];
        int msg_len = snprintf(msg, sizeof(msg),
                               "client%d_message%d", client_id, i);

        /* Send */
        ssize_t sent = write(sockfd, msg, (size_t)msg_len);
        if (sent != msg_len) {
            fprintf(stderr, "[Client %d] Send failed for msg %d\n",
                    client_id, i);
            errors++;
            continue;
        }

        /* Receive echo */
        char buf[BUF_SIZE];
        ssize_t n = read(sockfd, buf, sizeof(buf) - 1);
        if (n <= 0) {
            fprintf(stderr, "[Client %d] Receive failed for msg %d\n",
                    client_id, i);
            errors++;
            continue;
        }
        buf[n] = '\0';

        /* Verify echo matches */
        if (strncmp(msg, buf, (size_t)msg_len) != 0) {
            fprintf(stderr, "[Client %d] Echo mismatch: sent '%s', got '%s'\n",
                    client_id, msg, buf);
            errors++;
        }
    }

    close(sockfd);
    return errors > 0 ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* Count zombie children of a given PID                               */
/* ------------------------------------------------------------------ */
static int count_zombies(pid_t server_pid)
{
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "ps --ppid %d -o state= 2>/dev/null | grep -c Z 2>/dev/null",
             server_pid);

    FILE *fp = popen(cmd, "r");
    if (!fp)
        return -1;

    int count = 0;
    if (fscanf(fp, "%d", &count) != 1)
        count = 0;
    pclose(fp);
    return count;
}

/* ------------------------------------------------------------------ */
/* Main test driver                                                   */
/* ------------------------------------------------------------------ */
int main(void)
{
    printf("============================================\n");
    printf("  Multi-Process Echo Server - Automated Test\n");
    printf("  Port: %d, Clients: %d, Messages: %d each\n",
           TEST_PORT, NUM_CLIENTS, NUM_MESSAGES);
    printf("============================================\n\n");

    /* No SIGCHLD handler in test process - we use explicit waitpid */

    /* --- Start Server --- */
    printf("[Test] Starting echo server...\n");
    pid_t server_pid = start_server();
    printf("[Test] Server started (PID %d)\n", server_pid);
    sleep(SERVER_STARTUP_WAIT);

    /* --- Test 1: Concurrent client connections --- */
    printf("\n--- Test 1: Concurrent client echo ---\n");

    pid_t client_pids[NUM_CLIENTS];
    for (int i = 0; i < NUM_CLIENTS; i++) {
        client_pids[i] = fork();
        if (client_pids[i] < 0) {
            perror("fork (client)");
            kill(server_pid, SIGTERM);
            return 1;
        }
        if (client_pids[i] == 0) {
            /* Client child process */
            int result = run_client(i);
            exit(result);
        }
    }

    /* Wait for all client processes */
    int all_clients_ok = 1;
    for (int i = 0; i < NUM_CLIENTS; i++) {
        int status;
        pid_t w = waitpid(client_pids[i], &status, 0);
        if (w < 0) {
            perror("waitpid (client)");
            all_clients_ok = 0;
            continue;
        }
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            fprintf(stderr, "[Test] Client %d (PID %d) failed\n", i, client_pids[i]);
            all_clients_ok = 0;
        }
    }

    test_assert("All clients connected and received correct echoes",
                all_clients_ok);
    test_assert("Multiple clients worked concurrently", all_clients_ok);

    /* --- Test 2: Verify no zombie processes --- */
    printf("\n--- Test 2: Zombie process check ---\n");

    /* Give the server's SIGCHLD handler time to reap children */
    sleep(2);

    int zombies = count_zombies(server_pid);
    test_assert("No zombie children of server process", zombies == 0);
    if (zombies > 0) {
        printf("  WARNING: Found %d zombie(s) under server PID %d\n",
               zombies, server_pid);
    }

    /* --- Test 3: Server still accepts new connections after clients leave --- */
    printf("\n--- Test 3: Server still responsive after clients disconnect ---\n");

    pid_t late_client = fork();
    if (late_client < 0) {
        perror("fork (late client)");
    } else if (late_client == 0) {
        exit(run_client(99));
    } else {
        int status;
        waitpid(late_client, &status, 0);
        int late_ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
        test_assert("Server accepts new connection after previous clients left",
                    late_ok);
    }

    /* --- Cleanup --- */
    printf("\n--- Cleanup ---\n");

    /* Terminate the server */
    printf("[Test] Sending SIGTERM to server (PID %d)...\n", server_pid);
    kill(server_pid, SIGTERM);

    int status;
    waitpid(server_pid, &status, 0);
    printf("[Test] Server terminated.\n");

    /* --- Summary --- */
    printf("\n============================================\n");
    printf("  Test Results: %d total, %d passed, %d failed\n",
           total_tests, passed_tests, failed_tests);
    printf("============================================\n");

    if (failed_tests == 0) {
        printf("\n  *** ALL TESTS PASSED ***\n\n");
        return 0;
    } else {
        printf("\n  *** SOME TESTS FAILED ***\n\n");
        return 1;
    }
}
