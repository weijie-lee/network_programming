/*
 * rpc.h - Mini RPC (Remote Procedure Call) framework
 *
 * Provides a simple RPC mechanism over TCP with length-prefixed messages.
 *
 * Wire format:
 *   Request:  [4B total_len][4B function_id][4B request_id][payload...]
 *   Response: [4B total_len][4B request_id][4B status][payload...]
 *
 * total_len is the number of bytes following it (does not include itself).
 * All multi-byte integers are in network byte order.
 */

#ifndef RPC_H
#define RPC_H

#include <stdint.h>
#include <stddef.h>

/* Maximum number of registered RPC handlers */
#define RPC_MAX_HANDLERS 64

/* Maximum payload size */
#define RPC_MAX_PAYLOAD  (1024 * 1024)  /* 1 MB */

/* RPC status codes */
#define RPC_STATUS_OK            0
#define RPC_STATUS_ERROR        -1
#define RPC_STATUS_UNKNOWN_FUNC -2
#define RPC_STATUS_BAD_REQUEST  -3

/* ------------------------------------------------------------------ */
/* RPC request/response structures                                    */
/* ------------------------------------------------------------------ */

struct rpc_request {
    uint32_t function_id;
    uint32_t request_id;
    uint8_t *payload;       /* Caller-managed buffer */
    uint32_t payload_len;
};

struct rpc_response {
    uint32_t request_id;
    int32_t  status;
    uint8_t *payload;       /* Caller-managed buffer */
    uint32_t payload_len;
};

/* ------------------------------------------------------------------ */
/* Serialization / Deserialization                                    */
/* ------------------------------------------------------------------ */

/*
 * Serialize an RPC request into a buffer (with length prefix).
 *
 * @param req       Request to serialize
 * @param out_buf   Output buffer
 * @param buf_size  Size of the output buffer
 * @return          Total bytes written (including length prefix), or -1 on error
 */
int rpc_request_serialize(const struct rpc_request *req,
                          uint8_t *out_buf, size_t buf_size);

/*
 * Deserialize an RPC request from a buffer (after length prefix has been read).
 *
 * @param data      Input data (NOT including the length prefix)
 * @param data_len  Length of the input data
 * @param req       Output request structure
 * @return          0 on success, -1 on error
 *
 * NOTE: req->payload will point into `data`, so `data` must remain valid.
 */
int rpc_request_deserialize(const uint8_t *data, size_t data_len,
                            struct rpc_request *req);

/*
 * Serialize an RPC response into a buffer (with length prefix).
 *
 * @param resp      Response to serialize
 * @param out_buf   Output buffer
 * @param buf_size  Size of the output buffer
 * @return          Total bytes written (including length prefix), or -1 on error
 */
int rpc_response_serialize(const struct rpc_response *resp,
                           uint8_t *out_buf, size_t buf_size);

/*
 * Deserialize an RPC response from a buffer (after length prefix has been read).
 *
 * @param data      Input data (NOT including the length prefix)
 * @param data_len  Length of the input data
 * @param resp      Output response structure
 * @return          0 on success, -1 on error
 *
 * NOTE: resp->payload will point into `data`, so `data` must remain valid.
 */
int rpc_response_deserialize(const uint8_t *data, size_t data_len,
                             struct rpc_response *resp);

/* ------------------------------------------------------------------ */
/* Server side                                                        */
/* ------------------------------------------------------------------ */

/*
 * RPC handler function type.
 *
 * @param req_payload     Request payload data
 * @param req_payload_len Request payload length
 * @param resp_payload    Output response payload buffer (pre-allocated)
 * @param resp_payload_len In: buffer size, Out: actual response payload length
 * @return                RPC_STATUS_OK on success, error code otherwise
 */
typedef int32_t (*rpc_handler_fn)(const uint8_t *req_payload,
                                  uint32_t req_payload_len,
                                  uint8_t *resp_payload,
                                  uint32_t *resp_payload_len);

/*
 * Register an RPC handler for a given function ID.
 *
 * @param function_id  The function identifier
 * @param handler      The handler function
 * @return             0 on success, -1 on error (table full or duplicate)
 */
int rpc_server_register_handler(uint32_t function_id, rpc_handler_fn handler);

/*
 * Run the RPC server (blocking). Listens on the given port and
 * handles incoming RPC calls sequentially.
 *
 * @param port  TCP port to listen on
 * @return      Does not return on success; returns -1 on error
 */
int rpc_server_run(uint16_t port);

/* ------------------------------------------------------------------ */
/* Client side                                                        */
/* ------------------------------------------------------------------ */

/*
 * Connect to an RPC server.
 *
 * @param host  Server hostname or IP
 * @param port  Server port
 * @return      Socket fd on success, -1 on error
 */
int rpc_client_connect(const char *host, uint16_t port);

/*
 * Make an RPC call.
 *
 * @param sockfd        Connected socket (from rpc_client_connect)
 * @param function_id   The function to call
 * @param req_payload   Request payload (can be NULL if req_len == 0)
 * @param req_len       Request payload length
 * @param resp_payload  Buffer for response payload
 * @param resp_len      In: buffer size, Out: actual response payload length
 * @param out_status    Output: server-returned status code
 * @return              0 on success, -1 on error
 */
int rpc_client_call(int sockfd, uint32_t function_id,
                    const uint8_t *req_payload, uint32_t req_len,
                    uint8_t *resp_payload, uint32_t *resp_len,
                    int32_t *out_status);

/*
 * Close an RPC client connection.
 *
 * @param sockfd  Socket to close
 */
void rpc_client_close(int sockfd);

#endif /* RPC_H */
