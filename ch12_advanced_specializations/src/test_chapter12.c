/*
 * test_chapter12.c - Automated tests for Chapter 12 components
 *
 * Tests:
 *   1. TLV encode/decode roundtrip
 *   2. ICMP checksum calculation
 *   3. RPC serialization/deserialization roundtrip
 *   4. RPC server + client integration (fork-based)
 *
 * Usage: ./test_chapter12
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <arpa/inet.h>

#include "tlv.h"
#include "rpc.h"

/* Test counters */
static int g_tests_run = 0;
static int g_tests_passed = 0;
static int g_tests_failed = 0;

/* ------------------------------------------------------------------ */
/* Test macros                                                        */
/* ------------------------------------------------------------------ */
#define TEST_ASSERT(cond, msg) do { \
    g_tests_run++; \
    if (cond) { \
        g_tests_passed++; \
        printf("  [PASS] %s\n", msg); \
    } else { \
        g_tests_failed++; \
        printf("  [FAIL] %s (line %d)\n", msg, __LINE__); \
    } \
} while(0)

/* ------------------------------------------------------------------ */
/* ICMP checksum (same implementation as mini_ping)                   */
/* ------------------------------------------------------------------ */
static uint16_t icmp_checksum(void *data, int len)
{
    uint16_t *buf = (uint16_t *)data;
    uint32_t sum = 0;

    while (len > 1) {
        sum += *buf++;
        len -= 2;
    }
    if (len == 1)
        sum += *(uint8_t *)buf;

    sum = (sum >> 16) + (sum & 0xFFFF);
    sum += (sum >> 16);

    return (uint16_t)(~sum);
}

/* ------------------------------------------------------------------ */
/* Test 1: TLV encode/decode roundtrip                                */
/* ------------------------------------------------------------------ */
static void test_tlv(void)
{
    printf("\n--- Test: TLV Encode/Decode ---\n");

    uint8_t buffer[256];
    int offset = 0;
    int written;

    /* Encode uint32 */
    written = tlv_encode_uint32(0x0001, 12345, buffer + offset, sizeof(buffer) - offset);
    TEST_ASSERT(written == 8, "tlv_encode_uint32 returns 8 bytes (4 header + 4 value)");
    offset += written;

    /* Encode string */
    written = tlv_encode_string(0x0002, "Hello", buffer + offset, sizeof(buffer) - offset);
    TEST_ASSERT(written == 9, "tlv_encode_string(\"Hello\") returns 9 bytes (4 header + 5 chars)");
    offset += written;

    /* Encode another uint32 */
    written = tlv_encode_uint32(0x0003, 0, buffer + offset, sizeof(buffer) - offset);
    TEST_ASSERT(written == 8, "tlv_encode_uint32(0) returns 8 bytes");
    offset += written;

    /* Encode empty string */
    written = tlv_encode_string(0x0004, "", buffer + offset, sizeof(buffer) - offset);
    TEST_ASSERT(written == 4, "tlv_encode_string(\"\") returns 4 bytes (header only)");
    offset += written;

    /* Decode field 1: uint32 */
    struct tlv_field field;
    int consumed;
    int read_offset = 0;

    consumed = tlv_decode(buffer + read_offset, offset - read_offset, &field);
    TEST_ASSERT(consumed == 8, "tlv_decode field 1 consumes 8 bytes");
    TEST_ASSERT(field.type == 0x0001, "field 1 type is 0x0001");
    TEST_ASSERT(field.length == 4, "field 1 length is 4");

    uint32_t val32;
    int rc = tlv_decode_uint32(&field, &val32);
    TEST_ASSERT(rc == 0 && val32 == 12345, "field 1 value is 12345");
    read_offset += consumed;

    /* Decode field 2: string */
    consumed = tlv_decode(buffer + read_offset, offset - read_offset, &field);
    TEST_ASSERT(consumed == 9, "tlv_decode field 2 consumes 9 bytes");
    TEST_ASSERT(field.type == 0x0002, "field 2 type is 0x0002");

    char str_buf[64];
    rc = tlv_decode_string(&field, str_buf, sizeof(str_buf));
    TEST_ASSERT(rc == 0 && strcmp(str_buf, "Hello") == 0,
                "field 2 value is \"Hello\"");
    read_offset += consumed;

    /* Decode field 3: uint32 with value 0 */
    consumed = tlv_decode(buffer + read_offset, offset - read_offset, &field);
    TEST_ASSERT(consumed == 8, "tlv_decode field 3 consumes 8 bytes");
    rc = tlv_decode_uint32(&field, &val32);
    TEST_ASSERT(rc == 0 && val32 == 0, "field 3 value is 0");
    read_offset += consumed;

    /* Decode field 4: empty string */
    consumed = tlv_decode(buffer + read_offset, offset - read_offset, &field);
    TEST_ASSERT(consumed == 4, "tlv_decode field 4 consumes 4 bytes (empty)");
    TEST_ASSERT(field.type == 0x0004, "field 4 type is 0x0004");
    TEST_ASSERT(field.length == 0, "field 4 length is 0");
    read_offset += consumed;

    TEST_ASSERT(read_offset == offset, "All encoded bytes consumed");

    /* Error cases */
    consumed = tlv_decode(buffer, 2, &field);
    TEST_ASSERT(consumed == -1, "tlv_decode fails on truncated header");

    written = tlv_encode_uint32(0x0001, 1, buffer, 3);
    TEST_ASSERT(written == -1, "tlv_encode fails when buffer too small");
}

/* ------------------------------------------------------------------ */
/* Test 2: ICMP checksum                                              */
/* ------------------------------------------------------------------ */
static void test_icmp_checksum(void)
{
    printf("\n--- Test: ICMP Checksum ---\n");

    /* Test with known ICMP echo request packet */
    uint8_t pkt[8] = {
        0x08, 0x00,             /* Type=8 (Echo Request), Code=0 */
        0x00, 0x00,             /* Checksum placeholder */
        0x00, 0x01,             /* Identifier = 1 */
        0x00, 0x01              /* Sequence = 1 */
    };

    /* Calculate checksum */
    uint16_t cksum = icmp_checksum(pkt, sizeof(pkt));
    pkt[2] = (uint8_t)(cksum & 0xFF);
    pkt[3] = (uint8_t)((cksum >> 8) & 0xFF);

    /* Verify: checksum of entire packet with checksum field should be 0 */
    uint16_t verify = icmp_checksum(pkt, sizeof(pkt));
    TEST_ASSERT(verify == 0, "ICMP checksum verification (result should be 0)");

    /* Test with odd-length data */
    uint8_t odd_data[9] = {0x01, 0x02, 0x03, 0x04, 0x05,
                           0x06, 0x07, 0x08, 0x09};
    uint16_t cksum_odd = icmp_checksum(odd_data, sizeof(odd_data));
    TEST_ASSERT(cksum_odd != 0, "ICMP checksum of non-zero data is non-zero");

    /* Checksum of all zeros should be 0xFFFF */
    uint8_t zeros[8] = {0};
    uint16_t cksum_zeros = icmp_checksum(zeros, sizeof(zeros));
    TEST_ASSERT(cksum_zeros == 0xFFFF,
                "ICMP checksum of all zeros is 0xFFFF");
}

/* ------------------------------------------------------------------ */
/* Test 3: RPC serialization roundtrip                                */
/* ------------------------------------------------------------------ */
static void test_rpc_serialization(void)
{
    printf("\n--- Test: RPC Serialization ---\n");

    uint8_t buffer[1024];

    /* Test request serialization */
    uint8_t req_payload[] = {0x01, 0x02, 0x03, 0x04};
    struct rpc_request req = {
        .function_id = 42,
        .request_id = 100,
        .payload = req_payload,
        .payload_len = sizeof(req_payload)
    };

    int written = rpc_request_serialize(&req, buffer, sizeof(buffer));
    TEST_ASSERT(written == 4 + 4 + 4 + 4,
                "rpc_request_serialize writes correct length (16 bytes)");

    /* Verify length prefix */
    uint32_t net_len;
    memcpy(&net_len, buffer, 4);
    uint32_t body_len = ntohl(net_len);
    TEST_ASSERT(body_len == 12, "Request length prefix is 12 (4+4+4)");

    /* Deserialize (skip length prefix) */
    struct rpc_request req2;
    int rc = rpc_request_deserialize(buffer + 4, body_len, &req2);
    TEST_ASSERT(rc == 0, "rpc_request_deserialize succeeds");
    TEST_ASSERT(req2.function_id == 42, "Deserialized function_id is 42");
    TEST_ASSERT(req2.request_id == 100, "Deserialized request_id is 100");
    TEST_ASSERT(req2.payload_len == 4, "Deserialized payload_len is 4");
    TEST_ASSERT(memcmp(req2.payload, req_payload, 4) == 0,
                "Deserialized payload matches");

    /* Test response serialization */
    uint8_t resp_payload[] = {0xAA, 0xBB};
    struct rpc_response resp = {
        .request_id = 100,
        .status = RPC_STATUS_OK,
        .payload = resp_payload,
        .payload_len = sizeof(resp_payload)
    };

    written = rpc_response_serialize(&resp, buffer, sizeof(buffer));
    TEST_ASSERT(written == 4 + 4 + 4 + 2,
                "rpc_response_serialize writes correct length (14 bytes)");

    /* Deserialize response */
    memcpy(&net_len, buffer, 4);
    body_len = ntohl(net_len);

    struct rpc_response resp2;
    rc = rpc_response_deserialize(buffer + 4, body_len, &resp2);
    TEST_ASSERT(rc == 0, "rpc_response_deserialize succeeds");
    TEST_ASSERT(resp2.request_id == 100, "Deserialized response request_id is 100");
    TEST_ASSERT(resp2.status == RPC_STATUS_OK, "Deserialized status is OK");
    TEST_ASSERT(resp2.payload_len == 2, "Deserialized response payload_len is 2");

    /* Test empty payload */
    struct rpc_request req_empty = {
        .function_id = 1,
        .request_id = 1,
        .payload = NULL,
        .payload_len = 0
    };
    written = rpc_request_serialize(&req_empty, buffer, sizeof(buffer));
    TEST_ASSERT(written == 12, "Empty payload request is 12 bytes");
}

/* ------------------------------------------------------------------ */
/* Test 4: RPC integration test (fork server + client)                */
/* ------------------------------------------------------------------ */

/* ADD handler for test server */
static int32_t test_handle_add(const uint8_t *req_payload, uint32_t req_payload_len,
                               uint8_t *resp_payload, uint32_t *resp_payload_len)
{
    if (req_payload_len < 8) {
        *resp_payload_len = 0;
        return RPC_STATUS_BAD_REQUEST;
    }

    uint32_t net_a, net_b;
    memcpy(&net_a, req_payload, 4);
    memcpy(&net_b, req_payload + 4, 4);
    uint32_t a = ntohl(net_a);
    uint32_t b = ntohl(net_b);

    uint32_t result = a + b;
    uint32_t net_result = htonl(result);
    memcpy(resp_payload, &net_result, 4);
    *resp_payload_len = 4;

    return RPC_STATUS_OK;
}

/* ECHO handler for test server */
static int32_t test_handle_echo(const uint8_t *req_payload, uint32_t req_payload_len,
                                uint8_t *resp_payload, uint32_t *resp_payload_len)
{
    if (req_payload_len > *resp_payload_len) {
        *resp_payload_len = 0;
        return RPC_STATUS_ERROR;
    }
    memcpy(resp_payload, req_payload, req_payload_len);
    *resp_payload_len = req_payload_len;
    return RPC_STATUS_OK;
}

static void test_rpc_integration(void)
{
    printf("\n--- Test: RPC Integration (fork server + client) ---\n");

    uint16_t test_port = 19876;  /* Use a high port for testing */

    /* Register handlers (must be done before fork since globals are copied) */
    rpc_server_register_handler(1, test_handle_add);
    rpc_server_register_handler(2, test_handle_echo);

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        TEST_ASSERT(0, "fork() for RPC server");
        return;
    }

    if (pid == 0) {
        /* Child: run server (will be killed by parent) */
        /* Redirect stdout/stderr to suppress server output */
        freopen("/dev/null", "w", stdout);
        freopen("/dev/null", "w", stderr);
        rpc_server_run(test_port);
        _exit(0);
    }

    /* Parent: client */
    /* Give server time to start */
    usleep(200000);  /* 200ms */

    int sockfd = rpc_client_connect("127.0.0.1", test_port);
    TEST_ASSERT(sockfd >= 0, "Client connects to test server");

    if (sockfd >= 0) {
        /* Test ADD(10, 20) = 30 */
        uint8_t add_req[8];
        uint32_t na = htonl(10), nb = htonl(20);
        memcpy(add_req, &na, 4);
        memcpy(add_req + 4, &nb, 4);

        uint8_t resp_buf[256];
        uint32_t resp_len = sizeof(resp_buf);
        int32_t status;

        int rc = rpc_client_call(sockfd, 1, add_req, 8,
                                 resp_buf, &resp_len, &status);
        TEST_ASSERT(rc == 0, "ADD RPC call succeeds");
        TEST_ASSERT(status == RPC_STATUS_OK, "ADD status is OK");

        if (resp_len >= 4) {
            uint32_t net_result;
            memcpy(&net_result, resp_buf, 4);
            uint32_t result = ntohl(net_result);
            TEST_ASSERT(result == 30, "ADD(10, 20) = 30");
        } else {
            TEST_ASSERT(0, "ADD response has payload");
        }

        /* Test ECHO("test") */
        const char *echo_msg = "test";
        resp_len = sizeof(resp_buf);
        rc = rpc_client_call(sockfd, 2,
                             (const uint8_t *)echo_msg, (uint32_t)strlen(echo_msg),
                             resp_buf, &resp_len, &status);
        TEST_ASSERT(rc == 0, "ECHO RPC call succeeds");
        TEST_ASSERT(status == RPC_STATUS_OK, "ECHO status is OK");
        TEST_ASSERT(resp_len == strlen(echo_msg), "ECHO response length matches");

        if (resp_len == strlen(echo_msg)) {
            TEST_ASSERT(memcmp(resp_buf, echo_msg, resp_len) == 0,
                        "ECHO response content matches");
        }

        /* Test calling unknown function */
        resp_len = sizeof(resp_buf);
        rc = rpc_client_call(sockfd, 999, NULL, 0,
                             resp_buf, &resp_len, &status);
        TEST_ASSERT(rc == 0, "Unknown function call returns");
        TEST_ASSERT(status == RPC_STATUS_UNKNOWN_FUNC,
                    "Unknown function returns UNKNOWN_FUNC status");

        rpc_client_close(sockfd);
    }

    /* Clean up: kill server process */
    kill(pid, SIGTERM);
    waitpid(pid, NULL, 0);
}

/* ------------------------------------------------------------------ */
/* Main                                                               */
/* ------------------------------------------------------------------ */
int main(void)
{
    printf("============================================\n");
    printf("  Chapter 12 - Automated Tests\n");
    printf("============================================\n");

    test_tlv();
    test_icmp_checksum();
    test_rpc_serialization();
    test_rpc_integration();

    printf("\n============================================\n");
    printf("  Results: %d/%d passed, %d failed\n",
           g_tests_passed, g_tests_run, g_tests_failed);
    printf("============================================\n");

    return (g_tests_failed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
