#include "protocol.h"

#include <arpa/inet.h>
#include <errno.h>
#include <string.h>
#include <sys/socket.h>

/* ------------------------------------------------------------------ */
/*  send_n: send exactly n bytes, looping on partial writes / EINTR    */
/* ------------------------------------------------------------------ */
ssize_t send_n(int fd, const void *buf, size_t n)
{
    size_t      left = n;
    const char *p    = (const char *)buf;

    while (left > 0) {
        ssize_t written = send(fd, p, left, 0);
        if (written < 0) {
            if (errno == EINTR)
                continue;   /* interrupted by signal, retry */
            return -1;      /* real error */
        }
        p    += written;
        left -= written;
    }
    return (ssize_t)n;
}

/* ------------------------------------------------------------------ */
/*  recv_n: receive exactly n bytes, looping on partial reads / EINTR  */
/* ------------------------------------------------------------------ */
ssize_t recv_n(int fd, void *buf, size_t n)
{
    size_t left = n;
    char  *p    = (char *)buf;

    while (left > 0) {
        ssize_t nread = recv(fd, p, left, 0);
        if (nread < 0) {
            if (errno == EINTR)
                continue;   /* interrupted by signal, retry */
            return -1;      /* real error */
        }
        if (nread == 0)
            return 0;       /* peer closed connection */
        p    += nread;
        left -= nread;
    }
    return (ssize_t)n;
}

/* ------------------------------------------------------------------ */
/*  send_message: pack 4-byte length header + payload and send         */
/* ------------------------------------------------------------------ */
int send_message(int fd, const void *data, uint32_t len)
{
    /* Validate payload size */
    if (len > MAX_PAYLOAD_SIZE)
        return -1;

    /* Build header in network byte order */
    struct msg_header hdr;
    hdr.length = htonl(len);

    /* Send header */
    if (send_n(fd, &hdr, sizeof(hdr)) < 0)
        return -1;

    /* Send payload */
    if (len > 0) {
        if (send_n(fd, data, len) < 0)
            return -1;
    }

    return 0;
}

/* ------------------------------------------------------------------ */
/*  recv_message: receive header, validate, then receive payload       */
/* ------------------------------------------------------------------ */
int recv_message(int fd, void *buf, uint32_t buf_size, uint32_t *out_len)
{
    /* Receive the 4-byte header */
    struct msg_header hdr;
    ssize_t ret = recv_n(fd, &hdr, sizeof(hdr));
    if (ret == 0)
        return 0;   /* peer disconnected */
    if (ret < 0)
        return -1;  /* error */

    /* Convert length from network to host byte order */
    uint32_t payload_len = ntohl(hdr.length);

    /* Validate length */
    if (payload_len > MAX_PAYLOAD_SIZE || payload_len > buf_size)
        return -1;  /* message too large */

    /* Receive the payload */
    if (payload_len > 0) {
        ret = recv_n(fd, buf, payload_len);
        if (ret == 0)
            return 0;   /* peer disconnected mid-message */
        if (ret < 0)
            return -1;  /* error */
    }

    *out_len = payload_len;
    return 1;  /* success: one complete message received */
}
