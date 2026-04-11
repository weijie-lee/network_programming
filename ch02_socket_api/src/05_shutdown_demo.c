/*
 * 05_shutdown_demo.c - Demonstrate close() vs shutdown() and half-close
 *
 * Compile: gcc -Wall -Wextra -g -o 05_shutdown_demo 05_shutdown_demo.c
 * Run:     ./05_shutdown_demo
 *
 * This program forks into a server (child) and a client (parent).
 *
 * Demo 1 - Half-close with shutdown(SHUT_WR):
 *   Client sends data, then calls shutdown(SHUT_WR) to signal
 *   "I'm done sending." Server detects this (recv returns 0),
 *   then sends a final response back. Client can still receive it.
 *
 * Demo 2 - Fork and close() reference counting:
 *   A parent process forks after accepting a connection. Both
 *   parent and child hold a reference to the socket fd. Parent
 *   closing its copy does NOT send FIN - only when child also
 *   closes does the connection actually terminate.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define BUF_SIZE 1024

/*
 * Create a listening socket on localhost with a kernel-assigned port.
 * Returns the listening fd, and fills *port with the assigned port.
 */
static int create_listener(int *port)
{
    int listenfd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenfd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    int optval = 1;
    setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port        = htons(0);  /* kernel picks a port */

    if (bind(listenfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        exit(EXIT_FAILURE);
    }

    /* Retrieve the assigned port */
    socklen_t alen = sizeof(addr);
    if (getsockname(listenfd, (struct sockaddr *)&addr, &alen) < 0) {
        perror("getsockname");
        exit(EXIT_FAILURE);
    }
    *port = ntohs(addr.sin_port);

    if (listen(listenfd, 5) < 0) {
        perror("listen");
        exit(EXIT_FAILURE);
    }

    return listenfd;
}

/*
 * Connect to localhost on the given port.
 * Returns the connected fd.
 */
static int connect_to(int port)
{
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port        = htons(port);

    if (connect(sockfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        exit(EXIT_FAILURE);
    }

    return sockfd;
}

/* ===================================================================
 * Demo 1: Half-close with shutdown(SHUT_WR)
 * =================================================================== */
static void demo_half_close(void)
{
    printf("========================================\n");
    printf("Demo 1: Half-close with shutdown(SHUT_WR)\n");
    printf("========================================\n\n");

    int port;
    int listenfd = create_listener(&port);
    printf("[setup] Server listening on port %d\n", port);

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        exit(EXIT_FAILURE);
    }

    if (pid == 0) {
        /* ---- Child: acts as server ---- */
        close(listenfd);  /* not needed in client process, but we reuse below */

        /* Reconnect: child is actually client here for simplicity */
        /* Let's swap: child = server, parent = client */
        /* Re-fork design: child is server */
        exit(0);  /* placeholder, we use a different approach below */
    }

    /* Actually, let's use a cleaner design: fork for server side */
    waitpid(pid, NULL, 0);  /* clean up dummy fork */
    close(listenfd);

    /* Restart with clean fork: server in child, client in parent */
    listenfd = create_listener(&port);
    printf("[setup] Server re-listening on port %d\n", port);

    pid = fork();
    if (pid < 0) {
        perror("fork");
        exit(EXIT_FAILURE);
    }

    if (pid == 0) {
        /* ---- Child: SERVER ---- */
        int connfd = accept(listenfd, NULL, NULL);
        if (connfd < 0) {
            perror("server: accept");
            exit(EXIT_FAILURE);
        }
        close(listenfd);

        printf("[server] Client connected\n");

        /* Read all data from client until client shuts down writing */
        char buf[BUF_SIZE];
        ssize_t total = 0;
        ssize_t n;

        while ((n = recv(connfd, buf, sizeof(buf), 0)) > 0) {
            total += n;
            buf[n] = '\0';
            printf("[server] Received %zd bytes: \"%s\"\n", n, buf);
        }

        if (n == 0) {
            printf("[server] Client shut down writing (recv returned 0)\n");
            printf("[server] Total received: %zd bytes\n", total);
        } else {
            perror("[server] recv error");
        }

        /* Server can still send data back to client! */
        const char *response = "SERVER_FINAL_RESPONSE";
        printf("[server] Sending final response: \"%s\"\n", response);
        send(connfd, response, strlen(response), 0);

        close(connfd);
        printf("[server] Connection closed\n");
        exit(0);
    }

    /* ---- Parent: CLIENT ---- */
    close(listenfd);
    usleep(50000);  /* small delay to let server accept() */

    int sockfd = connect_to(port);
    printf("[client] Connected to server\n");

    /* Send multiple messages */
    const char *msgs[] = {"Hello", "World", "Shutdown_test"};
    for (int i = 0; i < 3; i++) {
        send(sockfd, msgs[i], strlen(msgs[i]), 0);
        printf("[client] Sent: \"%s\"\n", msgs[i]);
    }

    /* Half-close: tell server we're done writing */
    printf("[client] Calling shutdown(SHUT_WR) - half-close\n");
    if (shutdown(sockfd, SHUT_WR) < 0) {
        perror("shutdown");
    }

    /* We can still RECEIVE from server after shutdown(SHUT_WR) */
    char buf[BUF_SIZE];
    ssize_t n = recv(sockfd, buf, sizeof(buf) - 1, 0);
    if (n > 0) {
        buf[n] = '\0';
        printf("[client] Received from server after half-close: \"%s\"\n", buf);
    } else if (n == 0) {
        printf("[client] Server closed connection\n");
    } else {
        perror("[client] recv");
    }

    close(sockfd);
    printf("[client] Fully closed\n");

    waitpid(pid, NULL, 0);
    printf("\n");
}

/* ===================================================================
 * Demo 2: close() reference counting with fork()
 * =================================================================== */
static void demo_fork_close(void)
{
    printf("========================================\n");
    printf("Demo 2: close() reference counting with fork()\n");
    printf("========================================\n\n");

    int port;
    int listenfd = create_listener(&port);
    printf("[setup] Server listening on port %d\n", port);

    pid_t server_pid = fork();
    if (server_pid < 0) {
        perror("fork");
        exit(EXIT_FAILURE);
    }

    if (server_pid == 0) {
        /* ---- Child: SERVER ---- */
        int connfd = accept(listenfd, NULL, NULL);
        if (connfd < 0) {
            perror("server: accept");
            exit(EXIT_FAILURE);
        }
        close(listenfd);
        printf("[server] Accepted connection (fd=%d)\n", connfd);

        /*
         * Fork again to demonstrate reference counting.
         * After fork, both parent-server and child-server
         * have a reference to connfd.
         */
        pid_t worker = fork();
        if (worker < 0) {
            perror("fork worker");
            exit(EXIT_FAILURE);
        }

        if (worker == 0) {
            /* ---- Grandchild: WORKER ---- */
            printf("[worker] I also have connfd=%d\n", connfd);

            /* Read data from client */
            char buf[BUF_SIZE];
            ssize_t n = recv(connfd, buf, sizeof(buf) - 1, 0);
            if (n > 0) {
                buf[n] = '\0';
                printf("[worker] Received: \"%s\"\n", buf);

                /* Send response */
                const char *resp = "ACK_FROM_WORKER";
                send(connfd, resp, strlen(resp), 0);
            }

            /* Worker keeps the connection alive for a bit */
            usleep(200000);

            printf("[worker] Closing connfd - THIS sends FIN (last reference)\n");
            close(connfd);
            exit(0);
        }

        /*
         * Parent-server closes its copy of connfd.
         * Because the worker (child) still holds a reference,
         * this does NOT terminate the connection.
         */
        printf("[server] Parent closing connfd - does NOT send FIN yet\n");
        printf("[server] (worker still holds a reference)\n");
        close(connfd);

        waitpid(worker, NULL, 0);
        printf("[server] Worker finished\n");
        exit(0);
    }

    /* ---- Original parent: CLIENT ---- */
    close(listenfd);
    usleep(50000);

    int sockfd = connect_to(port);
    printf("[client] Connected to server\n");

    /* Send data */
    const char *msg = "Hello_Fork_Test";
    send(sockfd, msg, strlen(msg), 0);
    printf("[client] Sent: \"%s\"\n", msg);

    /* Receive response */
    char buf[BUF_SIZE];
    ssize_t n = recv(sockfd, buf, sizeof(buf) - 1, 0);
    if (n > 0) {
        buf[n] = '\0';
        printf("[client] Received: \"%s\"\n", buf);
    }

    /* Wait a bit, then check if connection is still alive */
    usleep(100000);

    /*
     * At this point, the server's parent has closed connfd,
     * but the worker still has it open. Let's verify by
     * trying to receive again - we should NOT get EOF yet.
     */
    n = recv(sockfd, buf, sizeof(buf) - 1, MSG_DONTWAIT);
    if (n == 0) {
        printf("[client] Connection closed by server (unexpected at this point)\n");
    } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        printf("[client] No data yet - connection still alive!\n");
        printf("[client] (server parent closed fd, but worker still has it)\n");
    } else if (n > 0) {
        buf[n] = '\0';
        printf("[client] Received more data: \"%s\"\n", buf);
    }

    /* Now wait for the worker to close - should get EOF */
    usleep(300000);
    n = recv(sockfd, buf, sizeof(buf) - 1, 0);
    if (n == 0) {
        printf("[client] Connection now closed (worker released last reference)\n");
    } else if (n > 0) {
        buf[n] = '\0';
        printf("[client] Received: \"%s\"\n", buf);
    }

    close(sockfd);

    waitpid(server_pid, NULL, 0);
    printf("\n");
}

int main(void)
{
    /* Ignore SIGPIPE */
    signal(SIGPIPE, SIG_IGN);

    printf("=== shutdown() vs close() demonstration ===\n\n");

    demo_half_close();
    demo_fork_close();

    printf("=== All demos complete ===\n");
    return 0;
}
