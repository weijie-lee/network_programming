/* Send N UDP datagrams to a lab target. Do not point this at a public address. */
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv) {
    const char *host = argc > 1 ? argv[1] : "10.200.0.2";
    int port = argc > 2 ? atoi(argv[2]) : 9;
    int count = argc > 3 ? atoi(argv[3]) : 1000;
    int size = argc > 4 ? atoi(argv[4]) : 64;
    if (size < 1 || size > 1400 || count < 1) {
        fprintf(stderr, "usage: %s host port count size\n", argv[0]);
        return 1;
    }

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        perror("socket");
        return 1;
    }
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(port);
    if (inet_pton(AF_INET, host, &dst.sin_addr) != 1) {
        fprintf(stderr, "bad host\n");
        return 1;
    }
    char buf[1400];
    memset(buf, 'x', size);
    for (int i = 0; i < count; i++) {
        if (sendto(fd, buf, size, 0, (struct sockaddr *)&dst, sizeof(dst)) < 0) {
            perror("sendto");
            close(fd);
            return 1;
        }
    }
    printf("sent %d datagrams of %d bytes to %s:%d\n", count, size, host, port);
    close(fd);
    return 0;
}
