/*
 * 04_rpc_client.c - RPC Client Demo
 *
 * Connects to the RPC server and calls:
 *   ADD(3, 5)        -> expects 8
 *   ECHO("Hello RPC") -> expects "Hello RPC"
 *   TIME()           -> prints server time
 *
 * Usage: ./rpc_client [host] [port]
 *   Default: localhost 9000
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>

#include "rpc.h"

/* Function IDs (must match server) */
#define FUNC_ADD  1
#define FUNC_ECHO 2
#define FUNC_TIME 3

/* ------------------------------------------------------------------ */
/* Call ADD(a, b)                                                     */
/* ------------------------------------------------------------------ */
static int call_add(int sockfd, uint32_t a, uint32_t b)
{
    /* Encode request payload: [4B a][4B b] */
    uint8_t req_payload[8];
    uint32_t net_a = htonl(a);
    uint32_t net_b = htonl(b);
    memcpy(req_payload, &net_a, 4);
    memcpy(req_payload + 4, &net_b, 4);

    uint8_t resp_payload[256];
    uint32_t resp_len = sizeof(resp_payload);
    int32_t status;

    printf("Calling ADD(%u, %u)...\n", a, b);

    if (rpc_client_call(sockfd, FUNC_ADD,
                        req_payload, sizeof(req_payload),
                        resp_payload, &resp_len, &status) < 0) {
        fprintf(stderr, "  RPC call failed\n");
        return -1;
    }

    if (status != RPC_STATUS_OK) {
        fprintf(stderr, "  Server returned error: %d\n", status);
        return -1;
    }

    if (resp_len < 4) {
        fprintf(stderr, "  Response too short\n");
        return -1;
    }

    uint32_t net_result;
    memcpy(&net_result, resp_payload, 4);
    uint32_t result = ntohl(net_result);

    printf("  Result: %u + %u = %u\n", a, b, result);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Call ECHO(message)                                                 */
/* ------------------------------------------------------------------ */
static int call_echo(int sockfd, const char *message)
{
    uint32_t msg_len = (uint32_t)strlen(message);

    uint8_t resp_payload[1024];
    uint32_t resp_len = sizeof(resp_payload);
    int32_t status;

    printf("Calling ECHO(\"%s\")...\n", message);

    if (rpc_client_call(sockfd, FUNC_ECHO,
                        (const uint8_t *)message, msg_len,
                        resp_payload, &resp_len, &status) < 0) {
        fprintf(stderr, "  RPC call failed\n");
        return -1;
    }

    if (status != RPC_STATUS_OK) {
        fprintf(stderr, "  Server returned error: %d\n", status);
        return -1;
    }

    /* Null-terminate the response */
    char echo_str[1024];
    uint32_t copy_len = resp_len;
    if (copy_len >= sizeof(echo_str)) copy_len = sizeof(echo_str) - 1;
    memcpy(echo_str, resp_payload, copy_len);
    echo_str[copy_len] = '\0';

    printf("  Result: \"%s\"\n", echo_str);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Call TIME()                                                        */
/* ------------------------------------------------------------------ */
static int call_time(int sockfd)
{
    uint8_t resp_payload[256];
    uint32_t resp_len = sizeof(resp_payload);
    int32_t status;

    printf("Calling TIME()...\n");

    if (rpc_client_call(sockfd, FUNC_TIME,
                        NULL, 0,
                        resp_payload, &resp_len, &status) < 0) {
        fprintf(stderr, "  RPC call failed\n");
        return -1;
    }

    if (status != RPC_STATUS_OK) {
        fprintf(stderr, "  Server returned error: %d\n", status);
        return -1;
    }

    /* Null-terminate the response */
    char time_str[256];
    uint32_t copy_len = resp_len;
    if (copy_len >= sizeof(time_str)) copy_len = sizeof(time_str) - 1;
    memcpy(time_str, resp_payload, copy_len);
    time_str[copy_len] = '\0';

    printf("  Server time: %s\n", time_str);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Main                                                               */
/* ------------------------------------------------------------------ */
int main(int argc, char *argv[])
{
    const char *host = "127.0.0.1";
    uint16_t port = 9000;

    if (argc >= 2) host = argv[1];
    if (argc >= 3) {
        int p = atoi(argv[2]);
        if (p <= 0 || p > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[2]);
            return EXIT_FAILURE;
        }
        port = (uint16_t)p;
    }

    printf("Connecting to RPC server at %s:%u...\n", host, port);

    int sockfd = rpc_client_connect(host, port);
    if (sockfd < 0) {
        fprintf(stderr, "Failed to connect to server\n");
        return EXIT_FAILURE;
    }

    printf("Connected!\n\n");

    /* Call ADD */
    call_add(sockfd, 3, 5);
    printf("\n");

    /* Call ADD with larger numbers */
    call_add(sockfd, 1000, 2345);
    printf("\n");

    /* Call ECHO */
    call_echo(sockfd, "Hello RPC");
    printf("\n");

    /* Call ECHO with another message */
    call_echo(sockfd, "Network Programming is fun!");
    printf("\n");

    /* Call TIME */
    call_time(sockfd);

    /* Clean up */
    printf("\nDone. Closing connection.\n");
    rpc_client_close(sockfd);

    return EXIT_SUCCESS;
}
