# 第二章：Socket API 基础

## 1. socket() 系统调用

### 函数原型

```c
#include <sys/socket.h>
int socket(int domain, int type, int protocol);
```

`socket()` 创建一个通信端点，返回一个文件描述符（file descriptor）。本质上，socket 就是一个特殊的文件描述符，可以用 `read()`/`write()` 等文件操作函数来操作。

### domain 参数（协议族）

| 值 | 含义 | 用途 |
|---|---|---|
| `AF_INET` | IPv4 协议族 | 最常用，IPv4 网络通信 |
| `AF_INET6` | IPv6 协议族 | IPv6 网络通信，也可处理 IPv4（双栈） |
| `AF_UNIX` / `AF_LOCAL` | Unix 域协议 | 同一台机器上的进程间通信（IPC），不经过网络栈，效率更高 |

> **注意**：`AF_` 前缀表示 Address Family，历史上还有 `PF_`（Protocol Family）前缀，在 Linux 中两者值相同（如 `AF_INET == PF_INET`），现代代码推荐使用 `AF_`。

### type 参数（套接字类型）

| 值 | 含义 | 对应协议 | 特点 |
|---|---|---|---|
| `SOCK_STREAM` | 字节流套接字 | TCP | 可靠、有序、双向、面向连接 |
| `SOCK_DGRAM` | 数据报套接字 | UDP | 无连接、不可靠、保留消息边界 |
| `SOCK_RAW` | 原始套接字 | IP 层 | 直接访问网络层，需要 root 权限 |

Linux 特有标志（可与 type 用 `|` 组合）：
- `SOCK_NONBLOCK`：创建时直接设为非阻塞模式（等价于之后调用 `fcntl()` 设置 `O_NONBLOCK`）
- `SOCK_CLOEXEC`：exec 时自动关闭（等价于 `fcntl()` 设置 `FD_CLOEXEC`）

### protocol 参数

通常设为 `0`，表示让内核根据 `domain` 和 `type` 自动选择协议：
- `AF_INET` + `SOCK_STREAM` → TCP（`IPPROTO_TCP`）
- `AF_INET` + `SOCK_DGRAM` → UDP（`IPPROTO_UDP`）
- `AF_INET` + `SOCK_RAW` → 需要指定具体协议，如 `IPPROTO_ICMP`

### 返回值

- 成功：返回非负整数，即文件描述符
- 失败：返回 `-1`，设置 `errno`

### 关键理解

socket 返回的 fd 和普通文件的 fd 统一编号。可以通过 `/proc/self/fd/` 观察到 socket fd 的存在。这体现了 Unix "万物皆文件" 的设计哲学。

```c
int sockfd = socket(AF_INET, SOCK_STREAM, 0);
// sockfd 就是一个普通的 int，例如值为 3
// 可在 /proc/self/fd/3 看到这个 socket
```

---

## 2. sockaddr 家族结构体

### 通用地址结构 sockaddr

```c
struct sockaddr {
    sa_family_t sa_family;   // 地址族（2 字节）
    char        sa_data[14]; // 协议地址（14 字节）
};
```

这是所有 socket API 函数（`bind()`、`connect()`、`accept()` 等）使用的通用地址类型。但它的 `sa_data` 字段不方便直接使用，因此各协议族定义了自己的地址结构体。

### IPv4 地址结构 sockaddr_in

```c
struct sockaddr_in {
    sa_family_t    sin_family;  // 地址族，必须为 AF_INET
    in_port_t      sin_port;    // 端口号（网络字节序，即大端序）
    struct in_addr sin_addr;    // IPv4 地址
    char           sin_zero[8]; // 填充，保证与 sockaddr 大小相同
};

struct in_addr {
    in_addr_t s_addr;           // 32 位 IPv4 地址（网络字节序）
};
```

### 为什么需要类型转换（cast）？

socket API 设计于 C 语言没有泛型/多态的年代。所有函数签名使用 `struct sockaddr *` 作为参数类型，但实际传递的可能是 `sockaddr_in`、`sockaddr_in6`、`sockaddr_un` 等不同结构体。使用时需要强制类型转换：

```c
struct sockaddr_in addr;
addr.sin_family = AF_INET;
addr.sin_port = htons(8080);
addr.sin_addr.s_addr = htonl(INADDR_ANY);

// bind() 的第二个参数是 struct sockaddr*
// 必须进行类型转换
bind(sockfd, (struct sockaddr *)&addr, sizeof(addr));
```

**这个转换是安全的**，因为：
1. 所有地址结构体的第一个成员都是 `sa_family`
2. 内核根据 `sa_family` 的值来判断实际类型
3. 内存布局兼容（`sockaddr_in` 通过 `sin_zero` 填充到与 `sockaddr` 相同大小）

### IPv6 地址结构 sockaddr_in6

```c
struct sockaddr_in6 {
    sa_family_t     sin6_family;   // AF_INET6
    in_port_t       sin6_port;     // 端口号（网络字节序）
    uint32_t        sin6_flowinfo; // 流信息
    struct in6_addr sin6_addr;     // IPv6 地址（128 位）
    uint32_t        sin6_scope_id; // 作用域 ID
};
```

### 新通用地址结构 sockaddr_storage

```c
struct sockaddr_storage {
    sa_family_t ss_family;
    // 足够大的空间，能容纳所有协议族的地址
    // 且满足对齐要求
};
```

在写协议无关的代码时（既支持 IPv4 又支持 IPv6），应该使用 `sockaddr_storage` 来存储地址。

---

## 3. bind()

### 函数原型

```c
int bind(int sockfd, const struct sockaddr *addr, socklen_t addrlen);
```

将一个本地地址（IP + 端口）绑定到 socket。通常 **服务端** 需要 bind，客户端一般不需要（内核自动分配临时端口）。

### 绑定特定地址 vs INADDR_ANY

```c
// 绑定到所有网络接口（推荐服务端用法）
addr.sin_addr.s_addr = htonl(INADDR_ANY);  // 0.0.0.0

// 绑定到特定接口
inet_pton(AF_INET, "192.168.1.100", &addr.sin_addr);
```

- `INADDR_ANY`（`0.0.0.0`）：监听所有网卡的所有 IP 地址。服务端最常用。
- 特定地址：只监听该 IP 对应的网卡。用于多网卡服务器需要限制监听范围的场景。

### 端口 0 自动分配

```c
addr.sin_port = htons(0);  // 让内核自动选择一个可用的临时端口
```

绑定后可以用 `getsockname()` 查询实际分配的端口号：

```c
struct sockaddr_in actual;
socklen_t len = sizeof(actual);
getsockname(sockfd, (struct sockaddr *)&actual, &len);
printf("Assigned port: %d\n", ntohs(actual.sin_port));
```

### 常见错误

- `EADDRINUSE`：地址已被占用。服务端重启时常见（TIME_WAIT 状态），可用 `SO_REUSEADDR` 解决。
- `EACCES`：绑定特权端口（< 1024）但没有 root 权限。

---

## 4. listen() 与 backlog

### 函数原型

```c
int listen(int sockfd, int backlog);
```

将 socket 从主动模式转为被动模式（监听模式），准备接受连接请求。只有调用了 `listen()` 的 socket 才能调用 `accept()`。

### backlog 参数

`backlog` 控制的是 **未完成连接队列** 的长度。Linux 内核中有两个队列：

#### SYN 队列（半连接队列）

- 存放已收到 SYN 但尚未完成三次握手的连接
- 大小由 `/proc/sys/net/ipv4/tcp_max_syn_backlog` 控制
- SYN Flood 攻击就是试图填满这个队列

#### Accept 队列（全连接队列）

- 存放已完成三次握手、等待 `accept()` 取走的连接
- **`backlog` 参数实际控制的就是这个队列的大小**
- 实际大小 = `min(backlog, /proc/sys/net/core/somaxconn)`
- 默认 `somaxconn` 为 4096（较新内核）

```c
listen(sockfd, 128);  // Accept 队列最大 128 个待处理连接
```

### 如果 Accept 队列满了会怎样？

当新的连接完成三次握手时，如果 Accept 队列已满：
- Linux 默认行为：**忽略客户端的 ACK**（不发送 RST），客户端会重传 ACK
- 可以通过 `/proc/sys/net/ipv4/tcp_abort_on_overflow` 改为发送 RST

### backlog 取值建议

- 开发测试：5-10 足够
- 生产高并发服务：1024 或更高（受 `somaxconn` 限制）
- 常见值：128（很多框架的默认值）

---

## 5. accept()

### 函数原型

```c
int accept(int sockfd, struct sockaddr *addr, socklen_t *addrlen);
```

从 Accept 队列中取出一个已完成连接，返回一个 **新的 socket 文件描述符**，用于与该客户端通信。

### 关键理解

- **返回的是新的 fd**：原来的 `sockfd`（监听 socket）继续用于 `accept()` 接受下一个连接，新返回的 fd 用于与这个特定客户端的数据收发。
- `addr` 和 `addrlen`：传出参数，内核填充客户端的地址信息。如果不需要可以传 `NULL`。
- `addrlen` 是 **值-结果参数（value-result）**：调用前设为缓冲区大小，返回后被设为实际地址大小。

### 阻塞行为

- **默认阻塞**：如果 Accept 队列为空，`accept()` 会阻塞，直到有新连接到来。
- **非阻塞**：如果 `sockfd` 设为非阻塞，队列为空时返回 `-1`，`errno` 设为 `EAGAIN` 或 `EWOULDBLOCK`。

### 典型用法

```c
struct sockaddr_in client_addr;
socklen_t client_len = sizeof(client_addr);

int connfd = accept(listenfd, (struct sockaddr *)&client_addr, &client_len);
if (connfd < 0) {
    perror("accept");
    continue;  // 继续等待下一个连接
}

// 打印客户端信息
char client_ip[INET_ADDRSTRLEN];
inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));
printf("Client connected: %s:%d\n", client_ip, ntohs(client_addr.sin_port));

// 使用 connfd 与客户端通信...
```

---

## 6. connect()

### 函数原型

```c
int connect(int sockfd, const struct sockaddr *addr, socklen_t addrlen);
```

客户端调用，向服务端发起连接请求（TCP 三次握手）。

### 阻塞行为

- **默认阻塞**：直到三次握手完成或超时/失败才返回。
- TCP 连接超时通常为 75 秒到数分钟（取决于重传策略）。
- 非阻塞模式下，`connect()` 立即返回 `-1`，`errno` 设为 `EINPROGRESS`，需要用 `select()`/`poll()`/`epoll` 检测连接完成。

### 常见错误

- `ECONNREFUSED`：目标端口没有进程在监听（服务端回复了 RST）
- `ETIMEDOUT`：连接超时（通常是中间网络不可达或被防火墙丢弃）
- `ENETUNREACH`：网络不可达

### 对于 UDP

`connect()` 在 UDP 上也可以调用，但含义不同：
- 不会发送任何数据包（不发起握手）
- 仅仅记录对端地址，后续可以用 `send()`/`recv()` 代替 `sendto()`/`recvfrom()`
- 内核会自动过滤不是来自该地址的数据报

---

## 7. send/recv vs write/read

### 基本对应关系

| socket 专用 | 通用文件 I/O | 说明 |
|---|---|---|
| `send(fd, buf, len, flags)` | `write(fd, buf, len)` | 发送数据 |
| `recv(fd, buf, len, flags)` | `read(fd, buf, len)` | 接收数据 |

`send()` 与 `write()` 的唯一区别是 `send()` 多一个 `flags` 参数。当 `flags=0` 时，`send()` 等价于 `write()`，`recv()` 等价于 `read()`。

### 重要的 flags

| 标志 | 用于 | 含义 |
|---|---|---|
| `MSG_WAITALL` | `recv` | 阻塞直到收满 `len` 字节（除非连接关闭/出错/被信号打断） |
| `MSG_DONTWAIT` | 两者 | 本次操作非阻塞（不改变 fd 本身的阻塞属性） |
| `MSG_PEEK` | `recv` | 查看数据但不从缓冲区移除（下次 recv 还能读到） |
| `MSG_NOSIGNAL` | `send` | 向已关闭连接发送数据时不产生 SIGPIPE 信号（返回 EPIPE 错误） |
| `MSG_MORE` | `send` | 提示内核还有更多数据要发送，先不要发送（类似 TCP_CORK） |

### TCP 流的重要特性：没有消息边界

**TCP 是字节流协议**，不保留消息边界：

```
发送端：send("Hello")  send("World")
接收端可能收到：recv → "HelloWorld"
或者：recv → "Hel"  recv → "loWorld"
```

因此必须处理 **部分读取（partial read）** 和 **部分写入（partial write）**：

```c
// 可靠发送 n 字节
ssize_t send_all(int fd, const void *buf, size_t n) {
    const char *p = buf;
    size_t remaining = n;
    while (remaining > 0) {
        ssize_t sent = send(fd, p, remaining, 0);
        if (sent <= 0) {
            if (sent < 0 && errno == EINTR) continue;
            return -1;
        }
        p += sent;
        remaining -= sent;
    }
    return n;
}
```

### recv() 返回 0 的含义

`recv()` 返回 0 表示 **对端已关闭连接**（收到了 FIN）。这是检测连接关闭的标准方式。

---

## 8. close() vs shutdown()

### close()

```c
int close(int fd);
```

- 将 fd 的引用计数减 1
- 当引用计数降到 0 时，内核关闭连接（发送 FIN）
- **同时关闭读和写两个方向**
- 如果有多个进程共享同一个 socket（如 `fork()` 后），只有最后一个 `close()` 才真正关闭连接

### shutdown()

```c
int shutdown(int sockfd, int how);
```

| how | 含义 |
|---|---|
| `SHUT_RD` | 关闭读方向，后续 `recv()` 返回 0 |
| `SHUT_WR` | 关闭写方向，发送 FIN 给对端（**半关闭，half-close**） |
| `SHUT_RDWR` | 关闭读写两个方向 |

### 关键区别

1. **引用计数**：`close()` 只减引用计数，`shutdown()` 直接作用于底层连接，不管引用计数。
2. **方向性**：`close()` 同时关闭读写，`shutdown()` 可以只关闭一个方向。
3. **fork 场景**：父子进程共享 socket 时，一方 `close()` 不会影响另一方。但任何一方 `shutdown(SHUT_WR)` 会立即发送 FIN。

### Half-Close（半关闭）

半关闭是一个重要概念。典型场景：

```
客户端                         服务端
  |------- 发送请求数据 -------->|
  |--- shutdown(SHUT_WR) ------>|  客户端告诉服务端：我发完了
  |                              |  服务端 recv() 返回 0
  |                              |  服务端处理数据...
  |<------ 发送响应数据 ---------|  服务端仍可以发送数据
  |<----- close() --------------|  服务端关闭连接
  |  客户端 recv() 返回 0        |
```

HTTP/1.0 就使用了类似的模式：客户端发完请求后半关闭，服务端发完响应后完全关闭。

---

## 9. inet_pton / inet_ntop

### 函数原型

```c
#include <arpa/inet.h>

// Presentation to Network: 字符串 → 二进制
int inet_pton(int af, const char *src, void *dst);

// Network to Presentation: 二进制 → 字符串
const char *inet_ntop(int af, const void *src, char *dst, socklen_t size);
```

**p = presentation（表示形式，即字符串），n = network（网络，即二进制）**

### inet_pton

```c
struct sockaddr_in addr;
int ret = inet_pton(AF_INET, "192.168.1.1", &addr.sin_addr);
// ret == 1: 成功
// ret == 0: 输入不是有效的 IP 地址
// ret == -1: af 参数不支持
```

### inet_ntop

```c
char ip_str[INET_ADDRSTRLEN];  // IPv4: 16 字节够用
// 或 char ip_str[INET6_ADDRSTRLEN];  // IPv6: 46 字节
inet_ntop(AF_INET, &addr.sin_addr, ip_str, sizeof(ip_str));
printf("IP: %s\n", ip_str);
```

### 旧函数（不推荐使用）

- `inet_addr()` / `inet_aton()`：只支持 IPv4，`inet_addr()` 无法区分错误和广播地址 `255.255.255.255`
- `inet_ntoa()`：使用静态缓冲区，非线程安全

**始终使用 `inet_pton()` 和 `inet_ntop()`**，它们同时支持 IPv4 和 IPv6。

---

## 10. 字节序转换：htons/htonl/ntohs/ntohl

### 背景

- **主机字节序（Host Byte Order）**：取决于 CPU 架构。x86/x86_64 是小端序（Little-Endian）。
- **网络字节序（Network Byte Order）**：固定为大端序（Big-Endian）。

网络协议中的多字节字段（端口号、IP 地址等）**必须使用网络字节序**。

### 转换函数

| 函数 | 含义 | 用途 |
|---|---|---|
| `htons()` | Host TO Network Short（16位） | 端口号 |
| `htonl()` | Host TO Network Long（32位） | IPv4 地址、其他 32 位值 |
| `ntohs()` | Network TO Host Short（16位） | 端口号 |
| `ntohl()` | Network TO Host Long（32位） | IPv4 地址、其他 32 位值 |

### 在哪些地方必须转换？

**需要转换的场景：**
```c
addr.sin_port = htons(8080);              // 设置端口号
addr.sin_addr.s_addr = htonl(INADDR_ANY); // 设置 IP 地址

printf("Port: %d\n", ntohs(addr.sin_port));  // 读取端口号
```

**不需要手动转换的场景：**
- `inet_pton()` 的输出已经是网络字节序
- `inet_ntop()` 的输入应该是网络字节序
- `INADDR_ANY` 实际值是 0，大小端无差别（但好习惯是仍然用 `htonl()`）

### 记忆技巧

- `h` = host（主机）
- `n` = network（网络）
- `s` = short（16 位，用于端口）
- `l` = long（32 位，用于 IPv4 地址）
- `to` = 转换方向

在大端机器上（如某些 ARM 配置），这些函数是空操作（no-op）。代码应该 **总是调用这些函数**，保证可移植性。

---

## 11. 错误处理

### errno 机制

几乎所有 socket 系统调用失败时都返回 `-1`，并设置全局变量 `errno`。

```c
#include <errno.h>   // errno 本身
#include <string.h>  // strerror()
#include <stdio.h>   // perror()
```

### 错误报告方式

```c
// 方式一：perror - 打印描述前缀 + 错误信息到 stderr
if (bind(sockfd, ...) < 0) {
    perror("bind");  // 输出：bind: Address already in use
    exit(EXIT_FAILURE);
}

// 方式二：strerror - 返回错误描述字符串
if (bind(sockfd, ...) < 0) {
    fprintf(stderr, "bind failed: %s\n", strerror(errno));
    exit(EXIT_FAILURE);
}

// 方式三：直接检查 errno 值
if (connect(sockfd, ...) < 0) {
    if (errno == ECONNREFUSED) {
        fprintf(stderr, "Server not running\n");
    } else if (errno == ETIMEDOUT) {
        fprintf(stderr, "Connection timed out\n");
    }
}
```

### 常见 socket 错误码

| errno | 含义 | 常见场景 |
|---|---|---|
| `EADDRINUSE` | 地址已被使用 | `bind()` 时端口已被占用 |
| `ECONNREFUSED` | 连接被拒绝 | `connect()` 时目标端口无服务 |
| `ECONNRESET` | 连接被对端重置 | 对端发送了 RST（如进程崩溃） |
| `ECONNABORTED` | 连接中止 | `accept()` 时连接在完成前被客户端中止 |
| `ETIMEDOUT` | 连接超时 | `connect()` 超时 |
| `EPIPE` | 管道断裂 | 向已关闭的连接写数据 |
| `EAGAIN` / `EWOULDBLOCK` | 资源暂时不可用 | 非阻塞模式下无数据可读或缓冲区满 |
| `EINTR` | 系统调用被信号中断 | 任何阻塞调用被信号打断 |
| `EACCES` | 权限不足 | 绑定特权端口但非 root |
| `EBADF` | 无效的文件描述符 | 使用已关闭或无效的 fd |

### EINTR 的处理

阻塞的系统调用可能被信号中断，返回 `EINTR`。正确做法是重试：

```c
ssize_t n;
again:
    n = recv(sockfd, buf, sizeof(buf), 0);
    if (n < 0) {
        if (errno == EINTR)
            goto again;  // 被信号打断，重试
        perror("recv");
        return -1;
    }
```

### SIGPIPE 信号

当向一个已被对端关闭的 TCP 连接写数据时：
- 第一次 `write()`/`send()`：对端回复 RST
- 第二次 `write()`/`send()`：产生 `SIGPIPE` 信号，默认终止进程

**解决方案（任选其一）：**
1. 忽略 SIGPIPE 信号：`signal(SIGPIPE, SIG_IGN);`（推荐，在 `main()` 开始时设置）
2. 使用 `send()` + `MSG_NOSIGNAL` 标志
3. 用 `sigaction()` 设置自定义处理函数

---

## 总结：完整的 TCP 通信流程

```
          服务端                              客户端
          ------                              ------
     socket()                            socket()
        |                                    |
     bind(IP, Port)                          |
        |                                    |
     listen(backlog)                         |
        |                                    |
     accept() ----阻塞等待-------            |
        |                           connect() → 三次握手
        |                                    |
     accept() 返回 connfd                    |
        |                                    |
     recv(connfd, ...)  ←←←←←←←←←  send(sockfd, ...)
        |                                    |
     send(connfd, ...)  →→→→→→→→→  recv(sockfd, ...)
        |                                    |
     close(connfd)                   close(sockfd)
```

### 必须牢记的要点

1. **字节序**：端口和 IP 地址存入结构体时必须转换为网络字节序
2. **类型转换**：`sockaddr_in *` 传给 API 时需要转为 `(struct sockaddr *)`
3. **部分读写**：TCP 是字节流，一次 `send()` 不保证对端一次 `recv()` 收到
4. **recv() 返回 0**：对端关闭了连接
5. **错误处理**：每个系统调用都要检查返回值
6. **EINTR**：阻塞调用被信号打断需要重试
7. **close vs shutdown**：`fork()` 场景下注意引用计数
