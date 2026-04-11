/*
 * 04_multiprocess_echo_server.c - Multi-process concurrent echo server
 *
 * Architecture:
 *   1. Main process: socket() -> bind() -> listen() -> accept() loop
 *   2. On accept: fork() a child process
 *   3. Child:  close(listenfd), echo loop with client, exit()
 *   4. Parent: close(connfd), continue accepting
 *   5. SIGCHLD handler reaps terminated children (no zombies)
 *
 * Usage: ./04_multiprocess_echo_server [port]
 *        Default port: 9000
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

#define DEFAULT_PORT 9000
#define BACKLOG      128
#define BUF_SIZE     4096

/* ------------------------------------------------------------------ */
/* SIGCHLD handler: reap all terminated children (non-blocking loop)  */
/* ------------------------------------------------------------------ */
static void sigchld_handler(int sig)
{
    (void)sig;
    int saved_errno = errno;

    pid_t pid;
    int status;
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        /* Using write() instead of printf() for async-signal safety */
        char msg[128];
        int len = snprintf(msg, sizeof(msg),
                           "[Parent] Reaped child PID %d\n", pid);
        if (len > 0) {
            (void)write(STDOUT_FILENO, msg, (size_t)len);
        }
    }

    errno = saved_errno;
}

static void install_sigchld_handler(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigchld_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;

    if (sigaction(SIGCHLD, &sa, NULL) < 0) {
        perror("sigaction");
        exit(1);
    }
}

/* ------------------------------------------------------------------ */
/* Child process: echo loop with one client                           */
/* ------------------------------------------------------------------ */
static void handle_client(int connfd, struct sockaddr_in *client_addr)
{
    char client_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &client_addr->sin_addr, client_ip, sizeof(client_ip));
    int client_port = ntohs(client_addr->sin_port);

    printf("[Child PID %d] Handling client %s:%d\n",
           getpid(), client_ip, client_port);

    char buf[BUF_SIZE];
    ssize_t n;

    while ((n = read(connfd, buf, sizeof(buf))) > 0) {
        /* Echo back exactly what was received */
        ssize_t total = 0;
        while (total < n) {
            ssize_t written = write(connfd, buf + total, (size_t)(n - total));
            if (written < 0) {
                if (errno == EINTR)
                    continue;
                perror("[Child] write");
                goto done;
            }
            total += written;
        }
    }

    if (n < 0 && errno != ECONNRESET) {
        perror("[Child] read");
    }

done:
    printf("[Child PID %d] Client %s:%d disconnected\n",
           getpid(), client_ip, client_port);
    close(connfd);
}

/* ------------------------------------------------------------------ */
/* Main: set up listening socket and accept/fork loop                 */
/* ------------------------------------------------------------------ */
int main(int argc, char *argv[])
{
    int port = DEFAULT_PORT;
    if (argc > 1) {
        port = atoi(argv[1]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[1]);
            return 1;
        }
    }

    /* Install SIGCHLD handler BEFORE any fork() */
    install_sigchld_handler();

    /* Create listening socket */
    int listenfd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenfd < 0) {
        perror("socket");
        return 1;
    }

    /* Allow address reuse (avoid "Address already in use" on restart) */
    int optval = 1;
    if (setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR,
                   &optval, sizeof(optval)) < 0) {
        perror("setsockopt(SO_REUSEADDR)");
        close(listenfd);
        return 1;
    }

    /* Bind to address */
    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family      = AF_INET;
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    server_addr.sin_port        = htons((uint16_t)port);

    if (bind(listenfd, (struct sockaddr *)&server_addr,
             sizeof(server_addr)) < 0) {
        perror("bind");
        close(listenfd);
        return 1;
    }

    /* Start listening */
    if (listen(listenfd, BACKLOG) < 0) {
        perror("listen");
        close(listenfd);
        return 1;
    }

    printf("[Server PID %d] Listening on port %d...\n", getpid(), port);

    /* Accept loop */
    while (1) {
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);

        /* accept() may be interrupted by SIGCHLD even with SA_RESTART
         * on some systems, so handle EINTR explicitly */
        int connfd = accept(listenfd, (struct sockaddr *)&client_addr,
                            &addr_len);
        if (connfd < 0) {
            if (errno == EINTR) {
                continue;  /* Interrupted by signal, retry */
            }
            perror("accept");
            continue;
        }

        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr,
                  client_ip, sizeof(client_ip));

        printf("[Parent PID %d] New connection from %s:%d (fd=%d)\n",
               getpid(), client_ip, ntohs(client_addr.sin_port), connfd);

        /* Fork a child to handle this client */
        pid_t pid = fork();
        if (pid < 0) {
            perror("fork");
            close(connfd);
            continue;
        }

        if (pid == 0) {
            /* Child process */
            close(listenfd);  /* Child does not need the listening socket */
            handle_client(connfd, &client_addr);
            exit(0);
        }

        /* Parent process */
        printf("[Parent PID %d] Forked child PID %d for client\n",
               getpid(), pid);
        close(connfd);  /* Parent must close connfd (child has its own copy) */
    }

    /* Not reached in normal operation */
    close(listenfd);
    return 0;
}
