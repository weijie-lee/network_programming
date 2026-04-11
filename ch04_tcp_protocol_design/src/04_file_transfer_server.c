/*
 * 04_file_transfer_server.c
 *
 * File transfer server using length-prefix protocol.
 *
 * Protocol flow per file:
 *   1. Receive metadata message: struct file_meta { filename, file_size }
 *   2. Receive file data in chunks (each chunk is a protocol message)
 *   3. Write received data to disk
 *   4. Send acknowledgment message back to client
 *   5. Support receiving multiple files per connection
 *
 * Usage: ./file_transfer_server <port> [output_dir]
 *        (output_dir defaults to ".")
 */

#include "protocol.h"

#include <arpa/inet.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

/* File metadata sent as the first message for each file transfer */
struct file_meta {
    char     filename[256];
    uint64_t file_size;
};

/* Acknowledgment message */
struct file_ack {
    uint32_t status;        /* 0 = success, non-zero = error code */
    char     message[256];
};

static int receive_one_file(int conn_fd, const char *output_dir)
{
    /* Step 1: receive file metadata */
    struct file_meta meta;
    uint32_t meta_len;

    int ret = recv_message(conn_fd, &meta, sizeof(meta), &meta_len);
    if (ret == 0) {
        return 0; /* client disconnected -- no more files */
    }
    if (ret < 0) {
        fprintf(stderr, "[server] Error receiving file metadata.\n");
        return -1;
    }
    if (meta_len != sizeof(meta)) {
        fprintf(stderr, "[server] Invalid metadata size: %u (expected %zu)\n",
                meta_len, sizeof(meta));
        return -1;
    }

    /* Ensure filename is null-terminated */
    meta.filename[sizeof(meta.filename) - 1] = '\0';

    printf("[server] Incoming file: \"%s\" (%lu bytes)\n",
           meta.filename, (unsigned long)meta.file_size);

    /* Build output path */
    char out_path[512];
    snprintf(out_path, sizeof(out_path), "%s/%s", output_dir, meta.filename);

    FILE *fp = fopen(out_path, "wb");
    if (!fp) {
        perror("fopen");
        /* Send error ack */
        struct file_ack ack;
        ack.status = 1;
        snprintf(ack.message, sizeof(ack.message), "Failed to create file");
        send_message(conn_fd, &ack, sizeof(ack));
        return -1;
    }

    /* Step 2: receive file data in chunks */
    uint64_t received = 0;
    char     chunk_buf[MAX_PAYLOAD_SIZE];
    uint32_t chunk_len;

    while (received < meta.file_size) {
        ret = recv_message(conn_fd, chunk_buf, sizeof(chunk_buf), &chunk_len);
        if (ret == 0) {
            fprintf(stderr, "[server] Client disconnected during transfer.\n");
            fclose(fp);
            return -1;
        }
        if (ret < 0) {
            fprintf(stderr, "[server] Error receiving file chunk.\n");
            fclose(fp);
            return -1;
        }

        /* Write chunk to file */
        size_t written = fwrite(chunk_buf, 1, chunk_len, fp);
        if (written != chunk_len) {
            fprintf(stderr, "[server] Error writing to file.\n");
            fclose(fp);
            return -1;
        }

        received += chunk_len;

        /* Progress indicator */
        printf("[server] Progress: %lu / %lu bytes (%.1f%%)\r",
               (unsigned long)received, (unsigned long)meta.file_size,
               meta.file_size > 0 ? (double)received / meta.file_size * 100.0 : 100.0);
        fflush(stdout);
    }
    printf("\n");

    fclose(fp);
    printf("[server] File \"%s\" saved to \"%s\"\n", meta.filename, out_path);

    /* Step 3: send acknowledgment */
    struct file_ack ack;
    ack.status = 0;
    snprintf(ack.message, sizeof(ack.message),
             "File received OK: %lu bytes", (unsigned long)received);

    if (send_message(conn_fd, &ack, sizeof(ack)) < 0) {
        fprintf(stderr, "[server] Error sending ack.\n");
        return -1;
    }

    printf("[server] Acknowledgment sent.\n");
    return 1; /* success, may have more files */
}

static void handle_client(int conn_fd, const char *cli_ip, int cli_port,
                          const char *output_dir)
{
    printf("[server] Client connected: %s:%d\n", cli_ip, cli_port);

    int file_count = 0;
    while (1) {
        int ret = receive_one_file(conn_fd, output_dir);
        if (ret == 0) {
            /* Client disconnected cleanly */
            break;
        }
        if (ret < 0) {
            /* Error during transfer */
            break;
        }
        file_count++;
        printf("[server] Files received so far: %d\n\n", file_count);
    }

    printf("[server] Client %s:%d disconnected. Total files: %d\n",
           cli_ip, cli_port, file_count);
    close(conn_fd);
}

int main(int argc, char *argv[])
{
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <port> [output_dir]\n", argv[0]);
        return EXIT_FAILURE;
    }

    int         port       = atoi(argv[1]);
    const char *output_dir = (argc >= 3) ? argv[2] : ".";

    /* Create output directory if it doesn't exist */
    mkdir(output_dir, 0755);

    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    int opt = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((uint16_t)port);

    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    if (listen(listen_fd, 5) < 0) {
        perror("listen");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    printf("[server] File transfer server listening on port %d\n", port);
    printf("[server] Output directory: %s\n", output_dir);

    while (1) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);
        int conn_fd = accept(listen_fd, (struct sockaddr *)&cli_addr, &cli_len);
        if (conn_fd < 0) {
            perror("accept");
            continue;
        }

        char cli_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &cli_addr.sin_addr, cli_ip, sizeof(cli_ip));
        int cli_port = ntohs(cli_addr.sin_port);

        handle_client(conn_fd, cli_ip, cli_port, output_dir);
    }

    close(listen_fd);
    return 0;
}
