/*
 * 03_keepalive_demo.c - TCP keepalive and application-level heartbeat demo
 *
 * Demonstrates:
 * 1. Setting TCP keepalive parameters (TCP_KEEPIDLE, TCP_KEEPINTVL, TCP_KEEPCNT)
 * 2. Detecting dead connections via keepalive
 * 3. Simple application-level heartbeat protocol
 *
 * Usage: ./03_keepalive_demo [server|client]
 *        server mode: listen, enable keepalive, respond to heartbeats
 *        client mode: connect, send heartbeats, detect dead server
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <sys/wait.h>
#include <poll.h>

#define PORT 19200
#define HEARTBEAT_INTERVAL 2   /* Send heartbeat every 2 seconds */
#define HEARTBEAT_TIMEOUT  3   /* Max missed heartbeats before disconnect */

/* Application-level heartbeat message types */
#define MSG_HEARTBEAT     0x01
#define MSG_HEARTBEAT_ACK 0x02
#define MSG_DATA          0x03

/* Simple message header for heartbeat protocol */
struct msg_header {
    uint8_t  type;       /* Message type */
    uint32_t seq;        /* Sequence number */
    uint32_t timestamp;  /* Seconds since epoch (truncated) */
} __attribute__((packed));

/* Enable TCP keepalive with custom parameters */
static int enable_keepalive(int fd, int idle, int interval, int count)
{
    int opt = 1;

    printf("  Setting TCP keepalive: idle=%ds, interval=%ds, count=%d\n",
           idle, interval, count);

    /* Enable keepalive */
    if (setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &opt, sizeof(opt)) < 0) {
        perror("SO_KEEPALIVE");
        return -1;
    }

    /* Idle time before first probe */
    if (setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle)) < 0) {
        perror("TCP_KEEPIDLE");
        return -1;
    }

    /* Interval between probes */
    if (setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval)) < 0) {
        perror("TCP_KEEPINTVL");
        return -1;
    }

    /* Number of probes before giving up */
    if (setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count)) < 0) {
        perror("TCP_KEEPCNT");
        return -1;
    }

    /* Verify settings */
    socklen_t len = sizeof(opt);
    getsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &opt, &len);
    printf("  Verified: SO_KEEPALIVE=%d\n", opt);

    getsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, &len);
    printf("  Verified: TCP_KEEPIDLE=%d\n", idle);

    getsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &interval, &len);
    printf("  Verified: TCP_KEEPINTVL=%d\n", interval);

    getsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &count, &len);
    printf("  Verified: TCP_KEEPCNT=%d\n", count);

    return 0;
}

/* Send a heartbeat message */
static int send_heartbeat(int fd, uint32_t seq)
{
    struct msg_header hdr;
    hdr.type = MSG_HEARTBEAT;
    hdr.seq = htonl(seq);
    hdr.timestamp = htonl((uint32_t)time(NULL));

    ssize_t n = send(fd, &hdr, sizeof(hdr), MSG_NOSIGNAL);
    if (n < 0) {
        if (errno == EPIPE || errno == ECONNRESET)
            printf("  Peer disconnected while sending heartbeat\n");
        else
            perror("send heartbeat");
        return -1;
    }
    return 0;
}

/* Send a heartbeat ACK */
static int send_heartbeat_ack(int fd, uint32_t seq)
{
    struct msg_header hdr;
    hdr.type = MSG_HEARTBEAT_ACK;
    hdr.seq = htonl(seq);
    hdr.timestamp = htonl((uint32_t)time(NULL));

    ssize_t n = send(fd, &hdr, sizeof(hdr), MSG_NOSIGNAL);
    if (n < 0) {
        perror("send heartbeat ack");
        return -1;
    }
    return 0;
}

/* Server: accept connection, enable keepalive, respond to heartbeats */
static void run_server(void)
{
    printf("[Server] Starting on port %d...\n", PORT);

    int srv_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (srv_fd < 0) {
        perror("socket");
        return;
    }

    int opt = 1;
    setsockopt(srv_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(PORT);

    if (bind(srv_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(srv_fd);
        return;
    }

    if (listen(srv_fd, 5) < 0) {
        perror("listen");
        close(srv_fd);
        return;
    }

    printf("[Server] Waiting for connection...\n");
    int cli_fd = accept(srv_fd, NULL, NULL);
    if (cli_fd < 0) {
        perror("accept");
        close(srv_fd);
        return;
    }
    printf("[Server] Client connected\n");

    /* Enable TCP keepalive with aggressive parameters */
    printf("[Server] Enabling TCP keepalive:\n");
    enable_keepalive(cli_fd, 10, 5, 3);

    /* Respond to heartbeats using poll */
    printf("[Server] Listening for heartbeats...\n");
    struct pollfd pfd;
    pfd.fd = cli_fd;
    pfd.events = POLLIN;

    int running = 1;
    while (running) {
        int ret = poll(&pfd, 1, 5000);  /* 5 second timeout */
        if (ret < 0) {
            perror("poll");
            break;
        }

        if (ret == 0) {
            printf("[Server] No data for 5s (keepalive will probe if idle)\n");
            continue;
        }

        if (pfd.revents & (POLLERR | POLLHUP)) {
            printf("[Server] Connection error/hangup detected\n");
            break;
        }

        if (pfd.revents & POLLIN) {
            struct msg_header hdr;
            ssize_t n = recv(cli_fd, &hdr, sizeof(hdr), 0);
            if (n <= 0) {
                if (n == 0)
                    printf("[Server] Client disconnected (recv returned 0)\n");
                else
                    perror("[Server] recv");
                break;
            }

            if ((size_t)n < sizeof(hdr)) {
                printf("[Server] Short read, ignoring\n");
                continue;
            }

            uint32_t seq = ntohl(hdr.seq);

            switch (hdr.type) {
            case MSG_HEARTBEAT:
                printf("[Server] Received HEARTBEAT seq=%u, sending ACK\n", seq);
                if (send_heartbeat_ack(cli_fd, seq) < 0)
                    running = 0;
                break;
            case MSG_DATA:
                printf("[Server] Received DATA seq=%u\n", seq);
                break;
            default:
                printf("[Server] Unknown message type: 0x%02x\n", hdr.type);
                break;
            }
        }
    }

    close(cli_fd);
    close(srv_fd);
    printf("[Server] Done\n");
}

/* Client: connect, send heartbeats, detect dead server */
static void run_client(void)
{
    printf("[Client] Connecting to localhost:%d...\n", PORT);

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(PORT);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        return;
    }
    printf("[Client] Connected\n");

    /* Also enable TCP keepalive on client side */
    printf("[Client] Enabling TCP keepalive:\n");
    enable_keepalive(fd, 10, 5, 3);

    /* Application-level heartbeat loop */
    printf("[Client] Starting heartbeat loop (interval=%ds, timeout=%d missed)\n",
           HEARTBEAT_INTERVAL, HEARTBEAT_TIMEOUT);

    uint32_t seq = 0;
    int missed = 0;
    int running = 1;

    while (running) {
        /* Send heartbeat */
        seq++;
        printf("[Client] Sending HEARTBEAT seq=%u\n", seq);
        if (send_heartbeat(fd, seq) < 0) {
            printf("[Client] Failed to send heartbeat, connection dead\n");
            break;
        }

        /* Wait for ACK with timeout */
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = POLLIN;

        int ret = poll(&pfd, 1, HEARTBEAT_INTERVAL * 1000);
        if (ret < 0) {
            perror("poll");
            break;
        }

        if (ret == 0) {
            missed++;
            printf("[Client] Heartbeat ACK timeout (missed=%d/%d)\n",
                   missed, HEARTBEAT_TIMEOUT);
            if (missed >= HEARTBEAT_TIMEOUT) {
                printf("[Client] Connection considered DEAD after %d missed heartbeats\n",
                       missed);
                break;
            }
            continue;
        }

        if (pfd.revents & (POLLERR | POLLHUP)) {
            printf("[Client] Connection error/hangup\n");
            break;
        }

        if (pfd.revents & POLLIN) {
            struct msg_header hdr;
            ssize_t n = recv(fd, &hdr, sizeof(hdr), 0);
            if (n <= 0) {
                if (n == 0)
                    printf("[Client] Server disconnected\n");
                else
                    perror("[Client] recv");
                break;
            }

            if (hdr.type == MSG_HEARTBEAT_ACK) {
                uint32_t ack_seq = ntohl(hdr.seq);
                printf("[Client] Received HEARTBEAT_ACK seq=%u (OK)\n", ack_seq);
                missed = 0;  /* Reset miss counter */
            }
        }
    }

    close(fd);
    printf("[Client] Done\n");
}

/*
 * Demo mode: fork server and client, exchange a few heartbeats, then exit
 */
static void run_demo(void)
{
    printf("=== Keepalive & Heartbeat Demo ===\n\n");

    signal(SIGPIPE, SIG_IGN);

    pid_t srv_pid = fork();
    if (srv_pid < 0) {
        perror("fork");
        return;
    }

    if (srv_pid == 0) {
        /* Child: run server */
        run_server();
        _exit(0);
    }

    /* Give server time to start */
    usleep(200000);

    pid_t cli_pid = fork();
    if (cli_pid < 0) {
        perror("fork");
        kill(srv_pid, SIGTERM);
        waitpid(srv_pid, NULL, 0);
        return;
    }

    if (cli_pid == 0) {
        /* Grandchild: run client for a few heartbeats then exit */
        run_client();
        _exit(0);
    }

    /* Parent: wait a few seconds, then kill both */
    sleep(8);
    printf("\n[Main] Stopping demo...\n");

    kill(cli_pid, SIGTERM);
    kill(srv_pid, SIGTERM);
    waitpid(cli_pid, NULL, 0);
    waitpid(srv_pid, NULL, 0);

    printf("[Main] Demo complete.\n");
}

int main(int argc, char *argv[])
{
    if (argc > 1) {
        if (strcmp(argv[1], "server") == 0) {
            signal(SIGPIPE, SIG_IGN);
            run_server();
        } else if (strcmp(argv[1], "client") == 0) {
            signal(SIGPIPE, SIG_IGN);
            run_client();
        } else {
            fprintf(stderr, "Usage: %s [server|client]\n", argv[0]);
            fprintf(stderr, "  No arguments: run demo (fork server + client)\n");
            return 1;
        }
    } else {
        run_demo();
    }

    return 0;
}
