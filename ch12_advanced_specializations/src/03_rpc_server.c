/*
 * 03_rpc_server.c - RPC Server Demo
 *
 * Registers three RPC handlers:
 *   ADD  (function_id=1) - Adds two uint32_t integers
 *   ECHO (function_id=2) - Echoes back a string
 *   TIME (function_id=3) - Returns the current server time as a string
 *
 * Usage: ./rpc_server [port]
 *   Default port: 9000
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <arpa/inet.h>

#include "rpc.h"

/* Function IDs */
#define FUNC_ADD  1
#define FUNC_ECHO 2
#define FUNC_TIME 3

/* ------------------------------------------------------------------ */
/* Handler: ADD                                                       */
/*   Request payload:  [4B a][4B b]  (network byte order)             */
/*   Response payload: [4B result]   (network byte order)             */
/* ------------------------------------------------------------------ */
static int32_t handle_add(const uint8_t *req_payload, uint32_t req_payload_len,
                          uint8_t *resp_payload, uint32_t *resp_payload_len)
{
    if (req_payload_len < 8) {
        fprintf(stderr, "  ADD: payload too short (need 8 bytes, got %u)\n",
                req_payload_len);
        *resp_payload_len = 0;
        return RPC_STATUS_BAD_REQUEST;
    }

    /* Decode two uint32_t values */
    uint32_t net_a, net_b;
    memcpy(&net_a, req_payload, 4);
    memcpy(&net_b, req_payload + 4, 4);
    uint32_t a = ntohl(net_a);
    uint32_t b = ntohl(net_b);

    uint32_t result = a + b;
    printf("  ADD(%u, %u) = %u\n", a, b, result);

    /* Encode result */
    uint32_t net_result = htonl(result);
    memcpy(resp_payload, &net_result, 4);
    *resp_payload_len = 4;

    return RPC_STATUS_OK;
}

/* ------------------------------------------------------------------ */
/* Handler: ECHO                                                      */
/*   Request payload:  string bytes (no null terminator)              */
/*   Response payload: same string bytes                              */
/* ------------------------------------------------------------------ */
static int32_t handle_echo(const uint8_t *req_payload, uint32_t req_payload_len,
                           uint8_t *resp_payload, uint32_t *resp_payload_len)
{
    /* Print the string for logging (null-terminate temporarily) */
    char tmp[1024];
    uint32_t copy_len = req_payload_len;
    if (copy_len >= sizeof(tmp)) copy_len = sizeof(tmp) - 1;
    memcpy(tmp, req_payload, copy_len);
    tmp[copy_len] = '\0';
    printf("  ECHO(\"%s\")\n", tmp);

    /* Echo back the same payload */
    if (req_payload_len > *resp_payload_len) {
        *resp_payload_len = 0;
        return RPC_STATUS_ERROR;
    }

    memcpy(resp_payload, req_payload, req_payload_len);
    *resp_payload_len = req_payload_len;

    return RPC_STATUS_OK;
}

/* ------------------------------------------------------------------ */
/* Handler: TIME                                                      */
/*   Request payload:  (empty)                                        */
/*   Response payload: time string bytes                              */
/* ------------------------------------------------------------------ */
static int32_t handle_time(const uint8_t *req_payload, uint32_t req_payload_len,
                           uint8_t *resp_payload, uint32_t *resp_payload_len)
{
    (void)req_payload;
    (void)req_payload_len;

    time_t now = time(NULL);
    struct tm tm_info;
    localtime_r(&now, &tm_info);

    char time_str[64];
    size_t len = strftime(time_str, sizeof(time_str),
                          "%Y-%m-%d %H:%M:%S", &tm_info);

    printf("  TIME() = \"%s\"\n", time_str);

    if (len > *resp_payload_len) {
        *resp_payload_len = 0;
        return RPC_STATUS_ERROR;
    }

    memcpy(resp_payload, time_str, len);
    *resp_payload_len = (uint32_t)len;

    return RPC_STATUS_OK;
}

/* ------------------------------------------------------------------ */
/* Main                                                               */
/* ------------------------------------------------------------------ */
int main(int argc, char *argv[])
{
    uint16_t port = 9000;

    if (argc >= 2) {
        int p = atoi(argv[1]);
        if (p <= 0 || p > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[1]);
            return EXIT_FAILURE;
        }
        port = (uint16_t)p;
    }

    /* Register RPC handlers */
    if (rpc_server_register_handler(FUNC_ADD, handle_add) < 0) {
        fprintf(stderr, "Failed to register ADD handler\n");
        return EXIT_FAILURE;
    }

    if (rpc_server_register_handler(FUNC_ECHO, handle_echo) < 0) {
        fprintf(stderr, "Failed to register ECHO handler\n");
        return EXIT_FAILURE;
    }

    if (rpc_server_register_handler(FUNC_TIME, handle_time) < 0) {
        fprintf(stderr, "Failed to register TIME handler\n");
        return EXIT_FAILURE;
    }

    printf("RPC Server starting on port %u\n", port);
    printf("Registered handlers: ADD(1), ECHO(2), TIME(3)\n");

    /* Run server (blocks) */
    if (rpc_server_run(port) < 0) {
        fprintf(stderr, "Server failed to start\n");
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
