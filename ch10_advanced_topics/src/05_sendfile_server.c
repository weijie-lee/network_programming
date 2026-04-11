/*
 * 05_sendfile_server.c - Static file server using sendfile() zero-copy
 *
 * Features:
 * - Accepts HTTP GET requests
 * - Parses request path
 * - Serves files from www/ directory using sendfile() zero-copy
 * - Supports Content-Type for: .html, .css, .js, .jpg, .png, .txt, .pdf
 * - Handles 404 Not Found
 * - Basic directory listing (when path ends with /)
 *
 * Usage: ./05_sendfile_server [port] [www_dir]
 *        Default: port=19400, www_dir=./www
 * Test:  curl http://localhost:19400/index.html
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sendfile.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define DEFAULT_PORT    19400
#define DEFAULT_WWW_DIR "./www"
#define BACKLOG         16
#define REQ_BUF_SIZE    4096
#define PATH_MAX_LEN    1024

static volatile int g_running = 1;
static char g_www_dir[PATH_MAX_LEN] = DEFAULT_WWW_DIR;

/* Signal handler for graceful shutdown */
static void handle_signal(int sig)
{
    (void)sig;
    g_running = 0;
}

/* Determine Content-Type from file extension */
static const char *get_content_type(const char *path)
{
    const char *ext = strrchr(path, '.');
    if (!ext) return "application/octet-stream";

    if (strcasecmp(ext, ".html") == 0 || strcasecmp(ext, ".htm") == 0)
        return "text/html; charset=utf-8";
    if (strcasecmp(ext, ".css") == 0)
        return "text/css; charset=utf-8";
    if (strcasecmp(ext, ".js") == 0)
        return "application/javascript; charset=utf-8";
    if (strcasecmp(ext, ".json") == 0)
        return "application/json; charset=utf-8";
    if (strcasecmp(ext, ".txt") == 0)
        return "text/plain; charset=utf-8";
    if (strcasecmp(ext, ".jpg") == 0 || strcasecmp(ext, ".jpeg") == 0)
        return "image/jpeg";
    if (strcasecmp(ext, ".png") == 0)
        return "image/png";
    if (strcasecmp(ext, ".gif") == 0)
        return "image/gif";
    if (strcasecmp(ext, ".pdf") == 0)
        return "application/pdf";
    if (strcasecmp(ext, ".ico") == 0)
        return "image/x-icon";

    return "application/octet-stream";
}

/* Send an HTTP error response */
static void send_error(int client_fd, int code, const char *reason)
{
    char body[512];
    int body_len = snprintf(body, sizeof(body),
        "<html><head><title>%d %s</title></head>"
        "<body><h1>%d %s</h1></body></html>\r\n",
        code, reason, code, reason);

    char header[512];
    int hdr_len = snprintf(header, sizeof(header),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Length: %d\r\n"
        "Connection: close\r\n"
        "\r\n",
        code, reason, body_len);

    send(client_fd, header, (size_t)hdr_len, MSG_NOSIGNAL);
    send(client_fd, body, (size_t)body_len, MSG_NOSIGNAL);
}

/* Send a directory listing as HTML */
static void send_directory_listing(int client_fd, const char *dir_path,
                                    const char *url_path)
{
    DIR *dir = opendir(dir_path);
    if (!dir) {
        send_error(client_fd, 403, "Forbidden");
        return;
    }

    /* Build HTML body */
    char body[8192];
    int pos = 0;
    pos += snprintf(body + pos, sizeof(body) - (size_t)pos,
        "<html><head><title>Index of %s</title></head>\n"
        "<body><h1>Index of %s</h1><hr><pre>\n",
        url_path, url_path);

    /* Parent directory link */
    if (strcmp(url_path, "/") != 0) {
        pos += snprintf(body + pos, sizeof(body) - (size_t)pos,
            "<a href=\"../\">../</a>\n");
    }

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;  /* Skip hidden files */

        char full_path[PATH_MAX_LEN];
        snprintf(full_path, sizeof(full_path), "%s/%s", dir_path, entry->d_name);

        struct stat st;
        if (stat(full_path, &st) < 0) continue;

        if (S_ISDIR(st.st_mode)) {
            pos += snprintf(body + pos, sizeof(body) - (size_t)pos,
                "<a href=\"%s/\">%s/</a>\n", entry->d_name, entry->d_name);
        } else {
            pos += snprintf(body + pos, sizeof(body) - (size_t)pos,
                "<a href=\"%s\">%s</a>  (%ld bytes)\n",
                entry->d_name, entry->d_name, (long)st.st_size);
        }
    }
    closedir(dir);

    pos += snprintf(body + pos, sizeof(body) - (size_t)pos,
        "</pre><hr></body></html>\r\n");

    /* Send HTTP response */
    char header[512];
    int hdr_len = snprintf(header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Length: %d\r\n"
        "Connection: close\r\n"
        "\r\n", pos);

    send(client_fd, header, (size_t)hdr_len, MSG_NOSIGNAL);
    send(client_fd, body, (size_t)pos, MSG_NOSIGNAL);
}

/*
 * Serve a file using sendfile() zero-copy.
 * This is the core function demonstrating the zero-copy technique.
 */
static void serve_file(int client_fd, const char *file_path)
{
    /* Open the file */
    int file_fd = open(file_path, O_RDONLY);
    if (file_fd < 0) {
        send_error(client_fd, 404, "Not Found");
        return;
    }

    /* Get file size */
    struct stat st;
    if (fstat(file_fd, &st) < 0) {
        send_error(client_fd, 500, "Internal Server Error");
        close(file_fd);
        return;
    }

    /* Build and send HTTP response header */
    const char *content_type = get_content_type(file_path);

    char header[512];
    int hdr_len = snprintf(header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %ld\r\n"
        "Connection: close\r\n"
        "\r\n",
        content_type, (long)st.st_size);

    /* Send header using regular write */
    if (send(client_fd, header, (size_t)hdr_len, MSG_NOSIGNAL) < 0) {
        close(file_fd);
        return;
    }

    /*
     * Send file content using sendfile() - ZERO COPY!
     *
     * sendfile(out_fd, in_fd, offset, count)
     * - Data goes directly from file's kernel page cache to socket buffer
     * - No copy to user space needed
     * - Much more efficient than read() + write() for static files
     */
    off_t offset = 0;
    size_t remaining = (size_t)st.st_size;

    printf("  Sending %s (%ld bytes) via sendfile()\n",
           file_path, (long)st.st_size);

    while (remaining > 0) {
        ssize_t sent = sendfile(client_fd, file_fd, &offset, remaining);
        if (sent < 0) {
            if (errno == EAGAIN || errno == EINTR)
                continue;
            perror("sendfile");
            break;
        }
        if (sent == 0) break;  /* EOF or connection closed */
        remaining -= (size_t)sent;
    }

    close(file_fd);
}

/* Parse HTTP GET request and extract path */
static int parse_request(const char *request, char *path, size_t path_size)
{
    /* Expect: GET /path HTTP/1.x */
    if (strncmp(request, "GET ", 4) != 0) {
        return -1;  /* Not a GET request */
    }

    const char *start = request + 4;
    const char *end = strchr(start, ' ');
    if (!end) end = strchr(start, '\r');
    if (!end) end = strchr(start, '\n');
    if (!end) return -1;

    size_t len = (size_t)(end - start);
    if (len >= path_size) len = path_size - 1;

    memcpy(path, start, len);
    path[len] = '\0';

    /* Basic security: reject paths with ".." */
    if (strstr(path, "..") != NULL) {
        return -1;
    }

    return 0;
}

/* Handle a single client connection */
static void handle_client(int client_fd, struct sockaddr_in *addr)
{
    char addr_str[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &addr->sin_addr, addr_str, sizeof(addr_str));
    printf("[%s:%d] ", addr_str, ntohs(addr->sin_port));

    /* Read the HTTP request */
    char request[REQ_BUF_SIZE];
    ssize_t n = recv(client_fd, request, sizeof(request) - 1, 0);
    if (n <= 0) {
        printf("Empty request\n");
        close(client_fd);
        return;
    }
    request[n] = '\0';

    /* Parse the request path */
    char url_path[PATH_MAX_LEN];
    if (parse_request(request, url_path, sizeof(url_path)) < 0) {
        printf("Bad request\n");
        send_error(client_fd, 400, "Bad Request");
        close(client_fd);
        return;
    }

    printf("GET %s -> ", url_path);

    /* Build full filesystem path */
    char full_path[PATH_MAX_LEN];
    snprintf(full_path, sizeof(full_path), "%s%s", g_www_dir, url_path);

    /* Check what the path points to */
    struct stat st;
    if (stat(full_path, &st) < 0) {
        printf("404 Not Found\n");
        send_error(client_fd, 404, "Not Found");
        close(client_fd);
        return;
    }

    if (S_ISDIR(st.st_mode)) {
        /* Try index.html first */
        char index_path[PATH_MAX_LEN];
        snprintf(index_path, sizeof(index_path), "%s/index.html", full_path);

        if (stat(index_path, &st) == 0 && S_ISREG(st.st_mode)) {
            printf("200 OK (index.html, %ld bytes)\n", (long)st.st_size);
            serve_file(client_fd, index_path);
        } else {
            printf("200 OK (directory listing)\n");
            send_directory_listing(client_fd, full_path, url_path);
        }
    } else if (S_ISREG(st.st_mode)) {
        printf("200 OK (%ld bytes, %s)\n",
               (long)st.st_size, get_content_type(full_path));
        serve_file(client_fd, full_path);
    } else {
        printf("403 Forbidden\n");
        send_error(client_fd, 403, "Forbidden");
    }

    close(client_fd);
}

int main(int argc, char *argv[])
{
    int port = DEFAULT_PORT;

    if (argc > 1) port = atoi(argv[1]);
    if (argc > 2) strncpy(g_www_dir, argv[2], sizeof(g_www_dir) - 1);

    /* Remove trailing slash from www_dir */
    size_t dirlen = strlen(g_www_dir);
    if (dirlen > 1 && g_www_dir[dirlen - 1] == '/')
        g_www_dir[dirlen - 1] = '\0';

    printf("=== sendfile() Static File Server ===\n");
    printf("Port: %d\n", port);
    printf("Root: %s\n", g_www_dir);

    /* Verify www directory exists */
    struct stat st;
    if (stat(g_www_dir, &st) < 0 || !S_ISDIR(st.st_mode)) {
        fprintf(stderr, "Error: www directory '%s' does not exist\n", g_www_dir);
        fprintf(stderr, "Create it with sample files first.\n");
        return 1;
    }

    /* Set up signal handlers */
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    /* Create server socket */
    int srv_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (srv_fd < 0) {
        perror("socket");
        return 1;
    }

    int opt = 1;
    setsockopt(srv_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(srv_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(srv_fd);
        return 1;
    }

    if (listen(srv_fd, BACKLOG) < 0) {
        perror("listen");
        close(srv_fd);
        return 1;
    }

    printf("Listening on http://0.0.0.0:%d/\n", port);
    printf("Try: curl http://localhost:%d/index.html\n\n", port);

    /* Main accept loop */
    while (g_running) {
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);

        int cli_fd = accept(srv_fd, (struct sockaddr *)&client_addr, &addr_len);
        if (cli_fd < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            break;
        }

        handle_client(cli_fd, &client_addr);
    }

    close(srv_fd);
    printf("\nServer stopped.\n");

    return 0;
}
