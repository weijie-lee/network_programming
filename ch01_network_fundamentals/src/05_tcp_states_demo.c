/*
 * 05_tcp_states_demo.c - Demonstrate TCP connection states
 *
 * Compile: gcc -Wall -Wextra -g -o bin/05_tcp_states_demo src/05_tcp_states_demo.c
 * Run:     sudo ./bin/05_tcp_states_demo   (may need root for ss/netstat)
 *
 * This program forks a child process as the server and uses the parent
 * as the client. At key points during the TCP lifecycle, it calls
 * ss(8) to display the current TCP states.
 *
 * TCP state transitions demonstrated:
 *   LISTEN -> SYN_SENT -> SYN_RECV -> ESTABLISHED ->
 *   FIN_WAIT_1 -> FIN_WAIT_2 -> TIME_WAIT -> CLOSED
 *   CLOSE_WAIT -> LAST_ACK -> CLOSED
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>

#define DEMO_PORT    19876   /* Use a high port to avoid conflicts */
#define BACKLOG      5
#define BUFSIZE      256

/*
 * Show TCP states for our demo port using the ss command.
 * Filters output to only show connections on DEMO_PORT.
 */
static void show_tcp_states(const char *label)
{
    char cmd[512];
    printf("\n--- TCP States [%s] ---\n", label);
    fflush(stdout);

    /*
     * ss -tn: show TCP connections (no DNS resolution)
     * grep: filter for our specific port
     * We also show LISTEN states with -a flag equivalent
     */
    snprintf(cmd, sizeof(cmd),
             "ss -tan state all '( sport = :%d or dport = :%d )' 2>/dev/null || "
             "netstat -tan 2>/dev/null | grep ':%d ' || "
             "echo '  (no connections found or ss/netstat unavailable)'",
             DEMO_PORT, DEMO_PORT, DEMO_PORT);
    system(cmd);
    printf("---\n\n");
    fflush(stdout);
}

/*
 * Server process (runs in child)
 *
 * Lifecycle:
 *   1. Create socket, bind, listen -> enters LISTEN state
 *   2. accept() -> connection enters ESTABLISHED state
 *   3. Receive data
 *   4. close() -> enters CLOSE_WAIT, then LAST_ACK, then CLOSED
 */
static void run_server(void)
{
    int listen_fd, conn_fd;
    struct sockaddr_in serv_addr, cli_addr;
    socklen_t cli_len = sizeof(cli_addr);
    char buf[BUFSIZE];

    /* Create TCP socket */
    listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("server: socket");
        exit(1);
    }

    /* Allow port reuse (important to avoid TIME_WAIT blocking) */
    int optval = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family      = AF_INET;
    serv_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  /* 127.0.0.1 */
    serv_addr.sin_port        = htons(DEMO_PORT);

    if (bind(listen_fd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("server: bind");
        close(listen_fd);
        exit(1);
    }

    if (listen(listen_fd, BACKLOG) < 0) {
        perror("server: listen");
        close(listen_fd);
        exit(1);
    }

    printf("[SERVER] Listening on port %d (state: LISTEN)\n", DEMO_PORT);
    fflush(stdout);

    /* Accept one connection */
    conn_fd = accept(listen_fd, (struct sockaddr *)&cli_addr, &cli_len);
    if (conn_fd < 0) {
        perror("server: accept");
        close(listen_fd);
        exit(1);
    }

    char cli_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &cli_addr.sin_addr, cli_ip, sizeof(cli_ip));
    printf("[SERVER] Accepted connection from %s:%d (state: ESTABLISHED)\n",
           cli_ip, ntohs(cli_addr.sin_port));
    fflush(stdout);

    /* Receive data */
    ssize_t n = recv(conn_fd, buf, sizeof(buf) - 1, 0);
    if (n > 0) {
        buf[n] = '\0';
        printf("[SERVER] Received: \"%s\"\n", buf);
    }

    /* Send response */
    const char *resp = "Hello from server!";
    send(conn_fd, resp, strlen(resp), 0);
    printf("[SERVER] Sent response: \"%s\"\n", resp);
    fflush(stdout);

    /*
     * Wait a bit before closing. When the client closes first,
     * the server side enters CLOSE_WAIT.
     */
    sleep(2);
    printf("[SERVER] About to close connection (will go through LAST_ACK -> CLOSED)\n");
    fflush(stdout);

    close(conn_fd);
    close(listen_fd);

    printf("[SERVER] Connection closed.\n");
    fflush(stdout);

    /* Give a moment for final state transitions */
    sleep(1);
    exit(0);
}

/*
 * Client process (runs in parent)
 *
 * Lifecycle:
 *   1. Create socket, connect() -> SYN_SENT -> ESTABLISHED
 *   2. Send data
 *   3. close() -> FIN_WAIT_1 -> FIN_WAIT_2 -> TIME_WAIT
 *   4. After 2*MSL timeout -> CLOSED
 */
static void run_client(pid_t server_pid)
{
    int sock_fd;
    struct sockaddr_in serv_addr;
    char buf[BUFSIZE];

    /* Wait for server to start listening */
    usleep(200000);  /* 200ms */

    show_tcp_states("After server LISTEN, before connect");

    /* Create TCP socket */
    sock_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (sock_fd < 0) {
        perror("client: socket");
        return;
    }

    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family      = AF_INET;
    serv_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    serv_addr.sin_port        = htons(DEMO_PORT);

    printf("[CLIENT] Connecting to 127.0.0.1:%d ...\n", DEMO_PORT);
    fflush(stdout);

    /*
     * connect() triggers the three-way handshake:
     *   Client: SYN_SENT -> (receives SYN+ACK) -> ESTABLISHED
     *   Server: LISTEN -> SYN_RECV -> ESTABLISHED
     */
    if (connect(sock_fd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("client: connect");
        close(sock_fd);
        return;
    }

    printf("[CLIENT] Connected! (state: ESTABLISHED)\n");
    fflush(stdout);

    show_tcp_states("After connect (ESTABLISHED)");

    /* Send data */
    const char *msg = "Hello from client!";
    send(sock_fd, msg, strlen(msg), 0);
    printf("[CLIENT] Sent: \"%s\"\n", msg);
    fflush(stdout);

    /* Receive response */
    ssize_t n = recv(sock_fd, buf, sizeof(buf) - 1, 0);
    if (n > 0) {
        buf[n] = '\0';
        printf("[CLIENT] Received: \"%s\"\n", buf);
    }
    fflush(stdout);

    /*
     * Client initiates close (active close):
     *   Client: ESTABLISHED -> FIN_WAIT_1 -> FIN_WAIT_2 -> TIME_WAIT
     *   Server: ESTABLISHED -> CLOSE_WAIT -> LAST_ACK -> CLOSED
     */
    printf("\n[CLIENT] Initiating close (active close)...\n");
    printf("[CLIENT] Expected states: FIN_WAIT_1 -> FIN_WAIT_2 -> TIME_WAIT\n");
    fflush(stdout);

    close(sock_fd);
    printf("[CLIENT] close() called.\n");
    fflush(stdout);

    /*
     * Show states right after client close.
     * The server has not closed yet, so we should see:
     *   Client side: FIN_WAIT_2 (or TIME_WAIT if server already closed)
     *   Server side: CLOSE_WAIT
     */
    usleep(500000);  /* 500ms - let state transition happen */
    show_tcp_states("After client close (expect FIN_WAIT_2 / CLOSE_WAIT)");

    /* Wait for server to close its end */
    sleep(3);
    show_tcp_states("After server close (expect TIME_WAIT)");

    printf("[CLIENT] Note: TIME_WAIT lasts for 2*MSL (typically 60 seconds).\n");
    printf("[CLIENT] This is normal and prevents old packets from\n");
    printf("[CLIENT] being confused with new connections on the same port.\n");
    printf("[CLIENT] Use SO_REUSEADDR to bind to a port in TIME_WAIT.\n\n");
    fflush(stdout);

    /* Wait for child (server) to exit */
    int status;
    waitpid(server_pid, &status, 0);
}

int main(void)
{
    printf("========================================\n");
    printf("  TCP States Demo\n");
    printf("========================================\n\n");
    printf("This program demonstrates TCP state transitions.\n");
    printf("Port: %d (loopback only)\n\n", DEMO_PORT);
    fflush(stdout);

    /* Ignore SIGCHLD to avoid zombie processes during demo */
    signal(SIGPIPE, SIG_IGN);

    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        return 1;
    } else if (pid == 0) {
        /* Child process: server */
        run_server();
        /* run_server calls exit() */
    } else {
        /* Parent process: client */
        run_client(pid);
    }

    printf("========================================\n");
    printf("  TCP State Transition Summary\n");
    printf("========================================\n\n");
    printf("Three-way handshake (connection establishment):\n");
    printf("  Client: CLOSED -> SYN_SENT -> ESTABLISHED\n");
    printf("  Server: CLOSED -> LISTEN -> SYN_RCVD -> ESTABLISHED\n\n");
    printf("Four-way handshake (connection termination):\n");
    printf("  Active closer: ESTABLISHED -> FIN_WAIT_1 -> FIN_WAIT_2 -> TIME_WAIT -> CLOSED\n");
    printf("  Passive closer: ESTABLISHED -> CLOSE_WAIT -> LAST_ACK -> CLOSED\n\n");

    return 0;
}
