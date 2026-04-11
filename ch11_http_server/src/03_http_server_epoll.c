/*
 * 03_http_server_epoll.c - High-performance epoll-based HTTP server
 *
 * Features:
 *   - Non-blocking sockets with epoll edge-triggered mode
 *   - Per-connection state machine for incremental HTTP parsing
 *   - Static file serving with sendfile(2) zero-copy optimization
 *   - Keep-alive support (reset parser, reuse connection)
 *   - Configurable document root and port via command line
 *   - Connection timeout for idle connections
 *   - Graceful shutdown on SIGINT/SIGTERM
 *   - Request logging to stdout
 *
 * Supported methods : GET, HEAD
 * Status codes      : 200, 400, 403, 404, 405, 500
 *
 * Usage: ./03_http_server_epoll [-p port] [-d docroot] [-t timeout_sec]
 *        Defaults: port=8080, docroot=./www, timeout=30
 */

#include "http_parser.h"
#include "http_response.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/sendfile.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Configuration defaults                                              */
/* ------------------------------------------------------------------ */

#define DEFAULT_PORT         8080
#define DEFAULT_DOCROOT      "./www"
#define DEFAULT_TIMEOUT_SEC  30
#define MAX_EVENTS           256
#define INPUT_BUF_SIZE       8192
#define OUTPUT_BUF_SIZE      (1024 * 1024)
#define MAX_CONNECTIONS      4096

/* ------------------------------------------------------------------ */
/* Per-connection context                                              */
/* ------------------------------------------------------------------ */

typedef enum {
    CONN_STATE_READING,     /* Waiting for / receiving request data     */
    CONN_STATE_SENDING,     /* Sending response headers (+body)         */
    CONN_STATE_SENDFILE,    /* Sending file body via sendfile()         */
    CONN_STATE_CLOSING      /* Marked for close on next pass            */
} conn_state_t;

struct connection {
    int             fd;
    conn_state_t    cstate;

    /* Input: raw bytes received so far */
    char            in_buf[INPUT_BUF_SIZE];
    int             in_len;

    /* HTTP parser (incremental) */
    struct http_request req;

    /* Output: serialized response header (+ small body) */
    char           *out_buf;
    int             out_len;
    int             out_sent;

    /* sendfile state for large file bodies */
    int             file_fd;
    off_t           file_offset;
    size_t          file_remaining;
    int             head_only;

    /* Timeout tracking */
    time_t          last_active;

    /* In-use flag */
    int             active;
};

/* ------------------------------------------------------------------ */
/* Globals                                                             */
/* ------------------------------------------------------------------ */

static volatile int g_running = 1;

static int          g_epfd     = -1;
static int          g_listenfd = -1;
static const char  *g_docroot  = DEFAULT_DOCROOT;
static int          g_timeout  = DEFAULT_TIMEOUT_SEC;

/* Simple fixed-size connection pool indexed by fd */
static struct connection *g_conns[MAX_CONNECTIONS];

/* ------------------------------------------------------------------ */
/* Signal handlers                                                     */
/* ------------------------------------------------------------------ */

static void signal_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

/* ------------------------------------------------------------------ */
/* Utility: set fd non-blocking                                        */
/* ------------------------------------------------------------------ */

static int set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

/* ------------------------------------------------------------------ */
/* Logging                                                             */
/* ------------------------------------------------------------------ */

static void log_request(const struct connection *conn, int status, int bytes)
{
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);

    char ts[64];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm);

    printf("[%s] %s %s %d %d\n",
           ts,
           conn->req.method[0] ? conn->req.method : "-",
           conn->req.url[0]    ? conn->req.url    : "-",
           status, bytes);
}

/* ------------------------------------------------------------------ */
/* Connection pool management                                          */
/* ------------------------------------------------------------------ */

static struct connection *conn_new(int fd)
{
    if (fd < 0 || fd >= MAX_CONNECTIONS)
        return NULL;

    struct connection *conn = calloc(1, sizeof(*conn));
    if (!conn) return NULL;

    conn->fd       = fd;
    conn->cstate   = CONN_STATE_READING;
    conn->file_fd  = -1;
    conn->active   = 1;
    conn->last_active = time(NULL);

    http_request_init(&conn->req);
    g_conns[fd] = conn;
    return conn;
}

static void conn_free(struct connection *conn)
{
    if (!conn) return;

    if (conn->fd >= 0 && conn->fd < MAX_CONNECTIONS)
        g_conns[conn->fd] = NULL;

    epoll_ctl(g_epfd, EPOLL_CTL_DEL, conn->fd, NULL);
    close(conn->fd);

    if (conn->out_buf) {
        free(conn->out_buf);
        conn->out_buf = NULL;
    }
    if (conn->file_fd >= 0) {
        close(conn->file_fd);
        conn->file_fd = -1;
    }
    http_request_reset(&conn->req);
    free(conn);
}

/* Reset connection for the next keep-alive request */
static void conn_reset_for_keepalive(struct connection *conn)
{
    http_request_reset(&conn->req);

    if (conn->out_buf) {
        free(conn->out_buf);
        conn->out_buf = NULL;
    }
    conn->out_len  = 0;
    conn->out_sent = 0;

    if (conn->file_fd >= 0) {
        close(conn->file_fd);
        conn->file_fd = -1;
    }
    conn->file_offset    = 0;
    conn->file_remaining = 0;
    conn->head_only      = 0;

    conn->cstate     = CONN_STATE_READING;
    conn->in_len     = 0;
    conn->last_active = time(NULL);

    /* Make sure we're listening for EPOLLIN */
    struct epoll_event ev;
    ev.events  = EPOLLIN | EPOLLET | EPOLLRDHUP;
    ev.data.fd = conn->fd;
    epoll_ctl(g_epfd, EPOLL_CTL_MOD, conn->fd, &ev);
}

/* ------------------------------------------------------------------ */
/* Path safety check                                                   */
/* ------------------------------------------------------------------ */

static int path_is_safe(const char *path)
{
    if (strstr(path, ".."))
        return 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Build an error response (small, fully buffered)                     */
/* ------------------------------------------------------------------ */

static void send_error(struct connection *conn, int code, int keep_alive)
{
    struct http_response resp;
    http_response_init(&resp);

    http_response_set_status(&resp, code, NULL);

    /* Small body with the error text */
    char body[128];
    int blen = snprintf(body, sizeof(body), "%d %s", code,
                        get_status_text(code));

    http_response_set_body(&resp, body, blen);
    http_response_add_header(&resp, "Content-Type", "text/plain");

    char cl[32];
    snprintf(cl, sizeof(cl), "%d", blen);
    http_response_add_header(&resp, "Content-Length", cl);
    http_response_add_header(&resp, "Connection",
                             keep_alive ? "keep-alive" : "close");
    http_response_add_header(&resp, "Server", "EpollHTTP/1.0");

    if (code == 405)
        http_response_add_header(&resp, "Allow", "GET, HEAD");

    conn->out_buf = malloc(OUTPUT_BUF_SIZE);
    if (!conn->out_buf) {
        http_response_destroy(&resp);
        conn->cstate = CONN_STATE_CLOSING;
        return;
    }

    conn->out_len = http_response_serialize(&resp, conn->out_buf,
                                            OUTPUT_BUF_SIZE, 0);
    conn->out_sent = 0;
    conn->head_only = 0;
    conn->file_fd = -1;

    log_request(conn, code, conn->out_len);
    http_response_destroy(&resp);

    conn->cstate = CONN_STATE_SENDING;

    /* Register for EPOLLOUT */
    struct epoll_event ev;
    ev.events  = EPOLLOUT | EPOLLET | EPOLLRDHUP;
    ev.data.fd = conn->fd;
    epoll_ctl(g_epfd, EPOLL_CTL_MOD, conn->fd, &ev);
}

/* ------------------------------------------------------------------ */
/* Process a fully parsed HTTP request                                 */
/* ------------------------------------------------------------------ */

static void process_request(struct connection *conn)
{
    struct http_request *req = &conn->req;
    int keep_alive = req->keep_alive;

    /* Method check */
    if (strcmp(req->method, "GET") != 0 &&
        strcmp(req->method, "HEAD") != 0) {
        send_error(conn, 405, keep_alive);
        return;
    }

    conn->head_only = (strcmp(req->method, "HEAD") == 0);

    /* Extract and decode path */
    char raw_path[1024];
    url_extract_path(req->url, raw_path, sizeof(raw_path));

    char decoded_path[1024];
    url_decode(decoded_path, raw_path);

    if (!path_is_safe(decoded_path)) {
        send_error(conn, 403, keep_alive);
        return;
    }

    /* Build filesystem path */
    char filepath[2048];
    snprintf(filepath, sizeof(filepath), "%s%s", g_docroot, decoded_path);

    /* Append index.html for directory or trailing slash */
    size_t fplen = strlen(filepath);
    if (fplen > 0 && filepath[fplen - 1] == '/') {
        snprintf(filepath + fplen, sizeof(filepath) - fplen, "index.html");
    }

    struct stat st;
    if (stat(filepath, &st) == 0 && S_ISDIR(st.st_mode)) {
        snprintf(filepath + strlen(filepath),
                 sizeof(filepath) - strlen(filepath), "/index.html");
        if (stat(filepath, &st) != 0) {
            send_error(conn, 404, keep_alive);
            return;
        }
    }

    /* File must exist and be regular */
    if (stat(filepath, &st) != 0 || !S_ISREG(st.st_mode)) {
        send_error(conn, 404, keep_alive);
        return;
    }

    /* Check read permission */
    if (access(filepath, R_OK) != 0) {
        send_error(conn, 403, keep_alive);
        return;
    }

    /* Open file */
    int file_fd = open(filepath, O_RDONLY);
    if (file_fd < 0) {
        send_error(conn, 500, keep_alive);
        return;
    }

    /* Build response headers (no body in header buffer; body via sendfile) */
    struct http_response resp;
    http_response_init(&resp);
    http_response_set_status(&resp, 200, NULL);

    http_response_add_header(&resp, "Content-Type",
                             get_mime_type(filepath));

    char cl[32];
    snprintf(cl, sizeof(cl), "%ld", (long)st.st_size);
    http_response_add_header(&resp, "Content-Length", cl);

    http_response_add_header(&resp, "Connection",
                             keep_alive ? "keep-alive" : "close");
    http_response_add_header(&resp, "Server", "EpollHTTP/1.0");

    conn->out_buf = malloc(OUTPUT_BUF_SIZE);
    if (!conn->out_buf) {
        http_response_destroy(&resp);
        close(file_fd);
        conn->cstate = CONN_STATE_CLOSING;
        return;
    }

    /* Serialize headers only (no body — we use sendfile) */
    conn->out_len = http_response_serialize(&resp, conn->out_buf,
                                            OUTPUT_BUF_SIZE, 1);
    conn->out_sent = 0;

    /* Set up sendfile state */
    conn->file_fd        = file_fd;
    conn->file_offset    = 0;
    conn->file_remaining = (size_t)st.st_size;

    int total_bytes = conn->out_len + (int)st.st_size;
    log_request(conn, 200, total_bytes);

    http_response_destroy(&resp);

    conn->cstate = CONN_STATE_SENDING;

    /* Register for EPOLLOUT */
    struct epoll_event ev;
    ev.events  = EPOLLOUT | EPOLLET | EPOLLRDHUP;
    ev.data.fd = conn->fd;
    epoll_ctl(g_epfd, EPOLL_CTL_MOD, conn->fd, &ev);
}

/* ------------------------------------------------------------------ */
/* Event handlers                                                      */
/* ------------------------------------------------------------------ */

static void handle_accept(void)
{
    while (1) {
        struct sockaddr_in addr;
        socklen_t addrlen = sizeof(addr);
        int connfd = accept(g_listenfd, (struct sockaddr *)&addr, &addrlen);
        if (connfd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            if (errno == EINTR)
                continue;
            perror("accept");
            break;
        }

        if (connfd >= MAX_CONNECTIONS) {
            close(connfd);
            continue;
        }

        set_nonblocking(connfd);

        struct connection *conn = conn_new(connfd);
        if (!conn) {
            close(connfd);
            continue;
        }

        struct epoll_event ev;
        ev.events  = EPOLLIN | EPOLLET | EPOLLRDHUP;
        ev.data.fd = connfd;
        if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, connfd, &ev) < 0) {
            perror("epoll_ctl ADD");
            conn_free(conn);
        }
    }
}

static void handle_read(struct connection *conn)
{
    conn->last_active = time(NULL);

    /* ET mode: drain all available data */
    while (1) {
        int space = INPUT_BUF_SIZE - conn->in_len;
        if (space <= 0) {
            /* Buffer full — bad request */
            send_error(conn, 400, 0);
            return;
        }

        ssize_t n = read(conn->fd, conn->in_buf + conn->in_len, space);
        if (n > 0) {
            conn->in_len += (int)n;
        } else if (n == 0) {
            /* Peer closed */
            conn->cstate = CONN_STATE_CLOSING;
            return;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            if (errno == EINTR)
                continue;
            conn->cstate = CONN_STATE_CLOSING;
            return;
        }
    }

    /* Try to parse */
    int consumed = http_request_parse(&conn->req, conn->in_buf, conn->in_len);
    if (consumed < 0) {
        send_error(conn, 400, 0);
        return;
    }

    if (conn->req.state == HTTP_STATE_COMPLETE) {
        /* Shift unconsumed data */
        if (consumed < conn->in_len) {
            memmove(conn->in_buf, conn->in_buf + consumed,
                    conn->in_len - consumed);
            conn->in_len -= consumed;
        } else {
            conn->in_len = 0;
        }

        process_request(conn);
    }
    /* else: need more data, will come back on next EPOLLIN */
}

static void handle_write(struct connection *conn)
{
    conn->last_active = time(NULL);

    /* Phase 1: send header buffer */
    while (conn->out_sent < conn->out_len) {
        ssize_t n = write(conn->fd,
                          conn->out_buf + conn->out_sent,
                          conn->out_len - conn->out_sent);
        if (n > 0) {
            conn->out_sent += (int)n;
        } else if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return;  /* Will retry on next EPOLLOUT */
            if (errno == EINTR)
                continue;
            conn->cstate = CONN_STATE_CLOSING;
            return;
        }
    }

    /* Phase 2: send file body via sendfile (if applicable, not HEAD) */
    if (!conn->head_only && conn->file_fd >= 0 &&
        conn->file_remaining > 0) {

        while (conn->file_remaining > 0) {
            ssize_t n = sendfile(conn->fd, conn->file_fd,
                                 &conn->file_offset,
                                 conn->file_remaining);
            if (n > 0) {
                conn->file_remaining -= n;
            } else if (n == 0) {
                break;  /* EOF on file */
            } else {
                if (errno == EAGAIN || errno == EWOULDBLOCK)
                    return;  /* Retry on next EPOLLOUT */
                if (errno == EINTR)
                    continue;
                conn->cstate = CONN_STATE_CLOSING;
                return;
            }
        }
    }

    /* Response fully sent */
    if (conn->file_fd >= 0) {
        close(conn->file_fd);
        conn->file_fd = -1;
    }

    /* Decide: keep-alive or close */
    if (conn->req.keep_alive) {
        conn_reset_for_keepalive(conn);
    } else {
        conn->cstate = CONN_STATE_CLOSING;
    }
}

/* ------------------------------------------------------------------ */
/* Timeout sweep                                                       */
/* ------------------------------------------------------------------ */

static void sweep_timeouts(void)
{
    time_t now = time(NULL);
    for (int i = 0; i < MAX_CONNECTIONS; i++) {
        struct connection *conn = g_conns[i];
        if (!conn || !conn->active)
            continue;
        if (now - conn->last_active > g_timeout) {
            conn_free(conn);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Create and bind listening socket                                    */
/* ------------------------------------------------------------------ */

static int create_listen_socket(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    set_nonblocking(fd);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        exit(EXIT_FAILURE);
    }

    if (listen(fd, 512) < 0) {
        perror("listen");
        close(fd);
        exit(EXIT_FAILURE);
    }

    return fd;
}

/* ------------------------------------------------------------------ */
/* Usage                                                               */
/* ------------------------------------------------------------------ */

static void usage(const char *prog)
{
    fprintf(stderr,
            "Usage: %s [-p port] [-d docroot] [-t timeout_sec]\n"
            "  -p port       Listen port (default %d)\n"
            "  -d docroot    Document root (default %s)\n"
            "  -t timeout    Idle timeout in seconds (default %d)\n",
            prog, DEFAULT_PORT, DEFAULT_DOCROOT, DEFAULT_TIMEOUT_SEC);
}

/* ------------------------------------------------------------------ */
/* Main event loop                                                     */
/* ------------------------------------------------------------------ */

int main(int argc, char *argv[])
{
    int port = DEFAULT_PORT;

    /* Parse command line */
    int opt;
    while ((opt = getopt(argc, argv, "p:d:t:h")) != -1) {
        switch (opt) {
        case 'p': port      = atoi(optarg);  break;
        case 'd': g_docroot = optarg;        break;
        case 't': g_timeout = atoi(optarg);  break;
        case 'h':
        default:
            usage(argv[0]);
            return (opt == 'h') ? 0 : 1;
        }
    }

    /* Set up signals */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigaction(SIGINT,  &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    /* Initialize connection pool */
    memset(g_conns, 0, sizeof(g_conns));

    /* Create listening socket */
    g_listenfd = create_listen_socket(port);

    /* Create epoll instance */
    g_epfd = epoll_create1(EPOLL_CLOEXEC);
    if (g_epfd < 0) {
        perror("epoll_create1");
        close(g_listenfd);
        return 1;
    }

    /* Register listen socket */
    struct epoll_event ev;
    ev.events  = EPOLLIN | EPOLLET;
    ev.data.fd = g_listenfd;
    if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, g_listenfd, &ev) < 0) {
        perror("epoll_ctl listenfd");
        close(g_epfd);
        close(g_listenfd);
        return 1;
    }

    printf("[EpollHTTP] Serving %s on port %d (timeout=%ds)\n",
           g_docroot, port, g_timeout);
    printf("[EpollHTTP] Press Ctrl+C to stop\n");

    struct epoll_event events[MAX_EVENTS];
    time_t last_sweep = time(NULL);

    while (g_running) {
        int nready = epoll_wait(g_epfd, events, MAX_EVENTS, 1000);
        if (nready < 0) {
            if (errno == EINTR)
                continue;
            perror("epoll_wait");
            break;
        }

        for (int i = 0; i < nready; i++) {
            int fd = events[i].data.fd;
            uint32_t evts = events[i].events;

            if (fd == g_listenfd) {
                handle_accept();
                continue;
            }

            struct connection *conn = (fd >= 0 && fd < MAX_CONNECTIONS)
                                      ? g_conns[fd] : NULL;
            if (!conn) continue;

            /* Error or hangup */
            if (evts & (EPOLLERR | EPOLLHUP | EPOLLRDHUP)) {
                conn_free(conn);
                continue;
            }

            /* Readable */
            if ((evts & EPOLLIN) && conn->cstate == CONN_STATE_READING) {
                handle_read(conn);
            }

            /* Check if conn was freed or state changed */
            conn = (fd >= 0 && fd < MAX_CONNECTIONS) ? g_conns[fd] : NULL;
            if (!conn) continue;

            /* Writable */
            if ((evts & EPOLLOUT) && conn->cstate == CONN_STATE_SENDING) {
                handle_write(conn);
            }

            /* Check again after write */
            conn = (fd >= 0 && fd < MAX_CONNECTIONS) ? g_conns[fd] : NULL;
            if (!conn) continue;

            if (conn->cstate == CONN_STATE_CLOSING) {
                conn_free(conn);
            }
        }

        /* Periodic timeout sweep (every ~5 seconds) */
        time_t now = time(NULL);
        if (now - last_sweep >= 5) {
            sweep_timeouts();
            last_sweep = now;
        }
    }

    /* Cleanup */
    printf("\n[EpollHTTP] Shutting down...\n");
    for (int i = 0; i < MAX_CONNECTIONS; i++) {
        if (g_conns[i])
            conn_free(g_conns[i]);
    }
    close(g_epfd);
    close(g_listenfd);
    printf("[EpollHTTP] Goodbye.\n");

    return 0;
}
