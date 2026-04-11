/*
 * 05_file_transfer_client.c
 *
 * File transfer client using length-prefix protocol.
 *
 * Protocol flow:
 *   1. Connect to server
 *   2. Send file metadata (filename + file size)
 *   3. Read file in chunks, send each chunk as a protocol message
 *   4. Wait for acknowledgment from server
 *   5. Display progress during transfer
 *
 * Usage: ./file_transfer_client <server_ip> <port> <filename>
 */

#include "protocol.h"

#include <arpa/inet.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

/* Must match server's definition */
struct file_meta {
    char     filename[256];
    uint64_t file_size;
};

struct file_ack {
    uint32_t status;
    char     message[256];
};

#define CHUNK_SIZE 8192 /* send file data in 8KB chunks */

static int transfer_file(int fd, const char *filepath)
{
    /* Get file info */
    struct stat st;
    if (stat(filepath, &st) < 0) {
        perror("stat");
        return -1;
    }

    uint64_t file_size = (uint64_t)st.st_size;

    /* Extract basename for the metadata */
    char path_copy[512];
    strncpy(path_copy, filepath, sizeof(path_copy) - 1);
    path_copy[sizeof(path_copy) - 1] = '\0';
    const char *fname = basename(path_copy);

    /* Open the file */
    FILE *fp = fopen(filepath, "rb");
    if (!fp) {
        perror("fopen");
        return -1;
    }

    /* Step 1: send file metadata */
    struct file_meta meta;
    memset(&meta, 0, sizeof(meta));
    strncpy(meta.filename, fname, sizeof(meta.filename) - 1);
    meta.file_size = file_size;

    printf("[client] Sending file: \"%s\" (%lu bytes)\n",
           fname, (unsigned long)file_size);

    if (send_message(fd, &meta, sizeof(meta)) < 0) {
        fprintf(stderr, "[client] Error sending metadata.\n");
        fclose(fp);
        return -1;
    }

    /* Step 2: send file data in chunks */
    char     chunk[CHUNK_SIZE];
    uint64_t total_sent = 0;

    while (total_sent < file_size) {
        /* Calculate how much to read this round */
        size_t to_read = CHUNK_SIZE;
        if (file_size - total_sent < to_read)
            to_read = (size_t)(file_size - total_sent);

        size_t nread = fread(chunk, 1, to_read, fp);
        if (nread == 0) {
            if (feof(fp))
                break;
            fprintf(stderr, "[client] Error reading file.\n");
            fclose(fp);
            return -1;
        }

        /* Send this chunk as a protocol message */
        if (send_message(fd, chunk, (uint32_t)nread) < 0) {
            fprintf(stderr, "[client] Error sending chunk.\n");
            fclose(fp);
            return -1;
        }

        total_sent += nread;

        /* Display progress */
        printf("[client] Progress: %lu / %lu bytes (%.1f%%)\r",
               (unsigned long)total_sent, (unsigned long)file_size,
               file_size > 0 ? (double)total_sent / file_size * 100.0 : 100.0);
        fflush(stdout);
    }
    printf("\n");

    fclose(fp);
    printf("[client] File data sent. Waiting for acknowledgment...\n");

    /* Step 3: receive acknowledgment */
    struct file_ack ack;
    uint32_t ack_len;
    int ret = recv_message(fd, &ack, sizeof(ack), &ack_len);
    if (ret <= 0) {
        fprintf(stderr, "[client] Error receiving ack (ret=%d).\n", ret);
        return -1;
    }

    ack.message[sizeof(ack.message) - 1] = '\0';

    if (ack.status == 0) {
        printf("[client] Server ACK: %s\n", ack.message);
    } else {
        fprintf(stderr, "[client] Server reported error (%u): %s\n",
                ack.status, ack.message);
        return -1;
    }

    return 0;
}

int main(int argc, char *argv[])
{
    if (argc != 4) {
        fprintf(stderr, "Usage: %s <server_ip> <port> <filename>\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *server_ip = argv[1];
    int         port      = atoi(argv[2]);
    const char *filepath  = argv[3];

    /* Create socket */
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    /* Connect to server */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((uint16_t)port);

    if (inet_pton(AF_INET, server_ip, &addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid address: %s\n", server_ip);
        close(fd);
        return EXIT_FAILURE;
    }

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        return EXIT_FAILURE;
    }

    printf("[client] Connected to %s:%d\n", server_ip, port);

    /* Transfer the file */
    int ret = transfer_file(fd, filepath);

    close(fd);

    if (ret == 0)
        printf("[client] Transfer complete.\n");
    else
        fprintf(stderr, "[client] Transfer failed.\n");

    return (ret == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
