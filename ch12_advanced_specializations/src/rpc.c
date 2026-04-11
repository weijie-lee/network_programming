/*
 * rpc.c - Mini RPC framework implementation
 *
 * Implements serialization, deserialization, server loop, and client call
 * using a length-prefixed TCP protocol.
 */

#include "rpc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <netdb.h>

/* ------------------------------------------------------------------ */
/* Internal: reliable read/write helpers                              */
/* ------------------------------------------------------------------ */

/* Read exactly `count` bytes from fd. Returns 0 on success, -1 on error/EOF. */
static int read_exact(int fd, void *buf, size_t count)
{
    uint8_t *p = (uint8_t *)buf;
    size_t remaining = count;

    while (remaining > 0) {
        ssize_t n = read(fd, p, remaining);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) {
            return -1;  /* EOF */
        }
        p += n;
        remaining -= (size_t)n;
    }
    return 0;
}

/* Write exactly `count` bytes to fd. Returns 0 on success, -1 on error. */
static int write_exact(int fd, const void *buf, size_t count)
{
    const uint8_t *p = (const uint8_t *)buf;
    size_t remaining = count;

    while (remaining > 0) {
        ssize_t n = write(fd, p, remaining);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        p += n;
        remaining -= (size_t)n;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Serialization: RPC Request                                         */
/*   Wire format: [4B total_len][4B function_id][4B request_id][payload] */
/* ------------------------------------------------------------------ */

int rpc_request_serialize(const struct rpc_request *req,
                          uint8_t *out_buf, size_t buf_size)
{
    if (!req || !out_buf) return -1;

    /* total_len = function_id(4) + request_id(4) + payload */
    uint32_t body_len = 4 + 4 + req->payload_len;
    size_t total = 4 + body_len;  /* length prefix + body */

    if (total > buf_size) return -1;

    uint8_t *p = out_buf;

    /* Length prefix */
    uint32_t net_len = htonl(body_len);
    memcpy(p, &net_len, 4);
    p += 4;

    /* Function ID */
    uint32_t net_fid = htonl(req->function_id);
    memcpy(p, &net_fid, 4);
    p += 4;

    /* Request ID */
    uint32_t net_rid = htonl(req->request_id);
    memcpy(p, &net_rid, 4);
    p += 4;

    /* Payload */
    if (req->payload_len > 0 && req->payload) {
        memcpy(p, req->payload, req->payload_len);
    }

    return (int)total;
}

int rpc_request_deserialize(const uint8_t *data, size_t data_len,
                            struct rpc_request *req)
{
    if (!data || !req) return -1;
    if (data_len < 8) return -1;  /* At least function_id + request_id */

    const uint8_t *p = data;

    uint32_t net_fid;
    memcpy(&net_fid, p, 4);
    req->function_id = ntohl(net_fid);
    p += 4;

    uint32_t net_rid;
    memcpy(&net_rid, p, 4);
    req->request_id = ntohl(net_rid);
    p += 4;

    req->payload_len = (uint32_t)(data_len - 8);
    if (req->payload_len > 0) {
        req->payload = (uint8_t *)p;  /* Points into data buffer */
    } else {
        req->payload = NULL;
    }

    return 0;
}

/* ------------------------------------------------------------------ */
/* Serialization: RPC Response                                        */
/*   Wire format: [4B total_len][4B request_id][4B status][payload]   */
/* ------------------------------------------------------------------ */

int rpc_response_serialize(const struct rpc_response *resp,
                           uint8_t *out_buf, size_t buf_size)
{
    if (!resp || !out_buf) return -1;

    uint32_t body_len = 4 + 4 + resp->payload_len;
    size_t total = 4 + body_len;

    if (total > buf_size) return -1;

    uint8_t *p = out_buf;

    /* Length prefix */
    uint32_t net_len = htonl(body_len);
    memcpy(p, &net_len, 4);
    p += 4;

    /* Request ID */
    uint32_t net_rid = htonl(resp->request_id);
    memcpy(p, &net_rid, 4);
    p += 4;

    /* Status */
    uint32_t net_status = htonl((uint32_t)resp->status);
    memcpy(p, &net_status, 4);
    p += 4;

    /* Payload */
    if (resp->payload_len > 0 && resp->payload) {
        memcpy(p, resp->payload, resp->payload_len);
    }

    return (int)total;
}

int rpc_response_deserialize(const uint8_t *data, size_t data_len,
                             struct rpc_response *resp)
{
    if (!data || !resp) return -1;
    if (data_len < 8) return -1;  /* At least request_id + status */

    const uint8_t *p = data;

    uint32_t net_rid;
    memcpy(&net_rid, p, 4);
    resp->request_id = ntohl(net_rid);
    p += 4;

    uint32_t net_status;
    memcpy(&net_status, p, 4);
    resp->status = (int32_t)ntohl(net_status);
    p += 4;

    resp->payload_len = (uint32_t)(data_len - 8);
    if (resp->payload_len > 0) {
        resp->payload = (uint8_t *)p;
    } else {
        resp->payload = NULL;
    }

    return 0;
}

/* ------------------------------------------------------------------ */
/* Server: handler registry                                           */
/* ------------------------------------------------------------------ */

static struct {
    uint32_t      function_id;
    rpc_handler_fn handler;
} g_handlers[RPC_MAX_HANDLERS];

static int g_handler_count = 0;

int rpc_server_register_handler(uint32_t function_id, rpc_handler_fn handler)
{
    if (!handler) return -1;
    if (g_handler_count >= RPC_MAX_HANDLERS) return -1;

    /* Check for duplicates */
    for (int i = 0; i < g_handler_count; i++) {
        if (g_handlers[i].function_id == function_id) {
            return -1;
        }
    }

    g_handlers[g_handler_count].function_id = function_id;
    g_handlers[g_handler_count].handler = handler;
    g_handler_count++;

    return 0;
}

static rpc_handler_fn find_handler(uint32_t function_id)
{
    for (int i = 0; i < g_handler_count; i++) {
        if (g_handlers[i].function_id == function_id) {
            return g_handlers[i].handler;
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Server: handle one client connection                               */
/* ------------------------------------------------------------------ */
static void handle_client(int client_fd)
{
    uint8_t len_buf[4];
    uint8_t *msg_buf = NULL;
    uint8_t resp_payload[4096];
    uint8_t send_buf[8192];

    while (1) {
        /* Read length prefix */
        if (read_exact(client_fd, len_buf, 4) < 0) {
            break;  /* Client disconnected */
        }

        uint32_t msg_len;
        memcpy(&msg_len, len_buf, 4);
        msg_len = ntohl(msg_len);

        if (msg_len == 0 || msg_len > RPC_MAX_PAYLOAD) {
            fprintf(stderr, "[RPC Server] Invalid message length: %u\n", msg_len);
            break;
        }

        /* Read message body */
        msg_buf = (uint8_t *)malloc(msg_len);
        if (!msg_buf) {
            fprintf(stderr, "[RPC Server] malloc failed\n");
            break;
        }

        if (read_exact(client_fd, msg_buf, msg_len) < 0) {
            free(msg_buf);
            break;
        }

        /* Deserialize request */
        struct rpc_request req;
        if (rpc_request_deserialize(msg_buf, msg_len, &req) < 0) {
            fprintf(stderr, "[RPC Server] Failed to deserialize request\n");
            free(msg_buf);
            break;
        }

        printf("[RPC Server] Received call: function_id=%u, request_id=%u, "
               "payload_len=%u\n",
               req.function_id, req.request_id, req.payload_len);

        /* Find and invoke handler */
        struct rpc_response resp;
        memset(&resp, 0, sizeof(resp));
        resp.request_id = req.request_id;

        rpc_handler_fn handler = find_handler(req.function_id);
        if (handler) {
            uint32_t resp_len = sizeof(resp_payload);
            resp.status = handler(req.payload, req.payload_len,
                                  resp_payload, &resp_len);
            resp.payload = resp_payload;
            resp.payload_len = resp_len;
        } else {
            fprintf(stderr, "[RPC Server] Unknown function_id: %u\n",
                    req.function_id);
            resp.status = RPC_STATUS_UNKNOWN_FUNC;
            resp.payload = NULL;
            resp.payload_len = 0;
        }

        /* Serialize and send response */
        int send_len = rpc_response_serialize(&resp, send_buf, sizeof(send_buf));
        if (send_len < 0) {
            fprintf(stderr, "[RPC Server] Failed to serialize response\n");
            free(msg_buf);
            break;
        }

        if (write_exact(client_fd, send_buf, (size_t)send_len) < 0) {
            fprintf(stderr, "[RPC Server] Failed to send response\n");
            free(msg_buf);
            break;
        }

        free(msg_buf);
        msg_buf = NULL;
    }

    close(client_fd);
}

/* ------------------------------------------------------------------ */
/* Server: main loop                                                  */
/* ------------------------------------------------------------------ */
int rpc_server_run(uint16_t port)
{
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        return -1;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(server_fd);
        return -1;
    }

    if (listen(server_fd, 16) < 0) {
        perror("listen");
        close(server_fd);
        return -1;
    }

    printf("[RPC Server] Listening on port %u (%d handlers registered)\n",
           port, g_handler_count);

    while (1) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(server_fd,
                               (struct sockaddr *)&client_addr, &client_len);
        if (client_fd < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            continue;
        }

        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));
        printf("[RPC Server] Client connected from %s:%u\n",
               client_ip, ntohs(client_addr.sin_port));

        /* Handle client (sequentially for simplicity) */
        handle_client(client_fd);

        printf("[RPC Server] Client disconnected\n");
    }

    close(server_fd);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Client: connect                                                    */
/* ------------------------------------------------------------------ */
int rpc_client_connect(const char *host, uint16_t port)
{
    if (!host) return -1;

    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);

    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        /* Try hostname resolution */
        struct hostent *he = gethostbyname(host);
        if (!he) {
            fprintf(stderr, "Cannot resolve host: %s\n", host);
            close(sockfd);
            return -1;
        }
        memcpy(&addr.sin_addr, he->h_addr_list[0], (size_t)he->h_length);
    }

    if (connect(sockfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(sockfd);
        return -1;
    }

    return sockfd;
}

/* ------------------------------------------------------------------ */
/* Client: make an RPC call                                           */
/* ------------------------------------------------------------------ */
int rpc_client_call(int sockfd, uint32_t function_id,
                    const uint8_t *req_payload, uint32_t req_len,
                    uint8_t *resp_payload, uint32_t *resp_len,
                    int32_t *out_status)
{
    static uint32_t s_request_id = 0;

    /* Build request */
    struct rpc_request req;
    req.function_id = function_id;
    req.request_id = ++s_request_id;
    req.payload = (uint8_t *)req_payload;
    req.payload_len = req_len;

    /* Serialize */
    uint8_t send_buf[8192];
    int send_len = rpc_request_serialize(&req, send_buf, sizeof(send_buf));
    if (send_len < 0) {
        fprintf(stderr, "[RPC Client] Failed to serialize request\n");
        return -1;
    }

    /* Send */
    if (write_exact(sockfd, send_buf, (size_t)send_len) < 0) {
        fprintf(stderr, "[RPC Client] Failed to send request\n");
        return -1;
    }

    /* Read response length prefix */
    uint8_t len_buf[4];
    if (read_exact(sockfd, len_buf, 4) < 0) {
        fprintf(stderr, "[RPC Client] Failed to read response length\n");
        return -1;
    }

    uint32_t msg_len;
    memcpy(&msg_len, len_buf, 4);
    msg_len = ntohl(msg_len);

    if (msg_len == 0 || msg_len > RPC_MAX_PAYLOAD) {
        fprintf(stderr, "[RPC Client] Invalid response length: %u\n", msg_len);
        return -1;
    }

    /* Read response body */
    uint8_t *msg_buf = (uint8_t *)malloc(msg_len);
    if (!msg_buf) {
        fprintf(stderr, "[RPC Client] malloc failed\n");
        return -1;
    }

    if (read_exact(sockfd, msg_buf, msg_len) < 0) {
        fprintf(stderr, "[RPC Client] Failed to read response body\n");
        free(msg_buf);
        return -1;
    }

    /* Deserialize response */
    struct rpc_response resp;
    if (rpc_response_deserialize(msg_buf, msg_len, &resp) < 0) {
        fprintf(stderr, "[RPC Client] Failed to deserialize response\n");
        free(msg_buf);
        return -1;
    }

    /* Copy results to caller */
    if (out_status) *out_status = resp.status;

    if (resp.payload_len > 0 && resp_payload && resp_len) {
        uint32_t copy_len = resp.payload_len;
        if (copy_len > *resp_len) copy_len = *resp_len;
        memcpy(resp_payload, resp.payload, copy_len);
        *resp_len = resp.payload_len;
    } else if (resp_len) {
        *resp_len = 0;
    }

    free(msg_buf);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Client: close connection                                           */
/* ------------------------------------------------------------------ */
void rpc_client_close(int sockfd)
{
    if (sockfd >= 0) {
        close(sockfd);
    }
}
