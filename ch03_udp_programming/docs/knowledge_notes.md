# 第三章：UDP编程

## 目录

1. [sendto/recvfrom API详解](#1-sendtorecvfrom-api详解)
2. [UDP无连接特性](#2-udp无连接特性)
3. [UDP数据报边界](#3-udp数据报边界)
4. [UDP丢包与乱序](#4-udp丢包与乱序)
5. [UDP适用场景](#5-udp适用场景)
6. [简单应用层协议设计](#6-简单应用层协议设计)
7. [在UDP上实现最简单的可靠性](#7-在udp上实现最简单的可靠性)

---

## 1. sendto/recvfrom API详解

### 1.1 sendto()

```c
#include <sys/socket.h>

ssize_t sendto(int sockfd, const void *buf, size_t len, int flags,
               const struct sockaddr *dest_addr, socklen_t addrlen);
```

**参数说明：**

| 参数 | 说明 |
|------|------|
| `sockfd` | UDP套接字文件描述符，由 `socket(AF_INET, SOCK_DGRAM, 0)` 创建 |
| `buf` | 发送数据缓冲区指针 |
| `len` | 要发送的数据长度（字节） |
| `flags` | 发送标志，通常为0 |
| `dest_addr` | 目标地址结构指针（`struct sockaddr_in` 强转为 `struct sockaddr *`） |
| `addrlen` | 地址结构大小，通常为 `sizeof(struct sockaddr_in)` |

**常用flags：**
- `0` — 默认行为，阻塞发送
- `MSG_DONTWAIT` — 非阻塞发送，若发送缓冲区满则返回 `EAGAIN/EWOULDBLOCK`
- `MSG_NOSIGNAL` — 不产生 `SIGPIPE` 信号（对UDP通常不适用，主要用于TCP）
- `MSG_CONFIRM` — 告知链路层对端仍可达（Linux特有，优化ARP缓存）
- `MSG_MORE` — 还有更多数据要发送，暂时不发送（类似TCP的 `TCP_CORK`）

**返回值：**
- 成功：返回发送的字节数（UDP通常等于 `len`，因为UDP是一次性发送整个数据报）
- 失败：返回 -1，设置 `errno`

**常见错误码：**
- `EMSGSIZE` — 数据报过大（超过路径MTU或65535-28字节的限制）
- `ENETUNREACH` — 网络不可达
- `EACCES` — 尝试发送广播但未设置 `SO_BROADCAST`
- `EAGAIN` / `EWOULDBLOCK` — 非阻塞模式下发送缓冲区满

**重要注意事项：**
- `sendto()` 成功仅表示数据已复制到内核缓冲区，**不代表对端已接收**
- UDP没有流控机制，发送速度过快可能导致本地或对端丢包
- 发送空数据报（`len=0`）是合法的，会发送一个只有UDP头的包

### 1.2 recvfrom()

```c
#include <sys/socket.h>

ssize_t recvfrom(int sockfd, void *buf, size_t len, int flags,
                 struct sockaddr *src_addr, socklen_t *addrlen);
```

**参数说明：**

| 参数 | 说明 |
|------|------|
| `sockfd` | UDP套接字文件描述符 |
| `buf` | 接收缓冲区指针 |
| `len` | 缓冲区大小 |
| `flags` | 接收标志，通常为0 |
| `src_addr` | 输出参数，接收发送方地址（可为NULL） |
| `addrlen` | 输入输出参数，传入地址结构大小，返回实际大小（若 `src_addr` 为NULL则也应为NULL） |

**常用flags：**
- `0` — 默认行为，阻塞接收
- `MSG_DONTWAIT` — 非阻塞接收
- `MSG_PEEK` — 窥视数据，不从缓冲区移除（下次recvfrom仍会读到同一数据报）
- `MSG_TRUNC` — 返回数据报的实际长度，即使超过buf大小（Linux特有）
- `MSG_WAITALL` — 对UDP无意义（UDP一次读取一个完整数据报）

**返回值：**
- 成功：返回接收到的字节数（0也是合法的，表示收到了空数据报）
- 失败：返回 -1，设置 `errno`

**关键行为：**
- 如果 `buf` 的长度小于数据报大小，**多余的数据会被截断丢弃**（无法再读取）
- `addrlen` 是值-结果参数：调用前必须初始化为 `sizeof(struct sockaddr_in)`
- 每次 `recvfrom()` 返回一个**完整的**数据报（或被截断的数据报）

### 1.3 sockaddr 参数详解

```c
struct sockaddr_in {
    sa_family_t    sin_family;  /* AF_INET */
    in_port_t      sin_port;    /* 端口号（网络字节序） */
    struct in_addr sin_addr;    /* IPv4地址 */
    char           sin_zero[8]; /* 填充字节，应置零 */
};

struct in_addr {
    in_addr_t s_addr;  /* 32位IPv4地址（网络字节序） */
};
```

**地址转换常用函数：**
```c
/* 字符串 -> 网络字节序 */
inet_pton(AF_INET, "192.168.1.1", &addr.sin_addr);

/* 网络字节序 -> 字符串 */
char ip_str[INET_ADDRSTRLEN];
inet_ntop(AF_INET, &addr.sin_addr, ip_str, sizeof(ip_str));

/* 端口号转换 */
addr.sin_port = htons(8080);       /* 主机字节序 -> 网络字节序 */
uint16_t port = ntohs(addr.sin_port); /* 网络字节序 -> 主机字节序 */
```

### 1.4 典型使用模式

**服务器端：**
```c
int sockfd = socket(AF_INET, SOCK_DGRAM, 0);

struct sockaddr_in serv_addr = {
    .sin_family = AF_INET,
    .sin_addr.s_addr = htonl(INADDR_ANY),
    .sin_port = htons(PORT)
};
bind(sockfd, (struct sockaddr *)&serv_addr, sizeof(serv_addr));

struct sockaddr_in cli_addr;
socklen_t cli_len = sizeof(cli_addr);
ssize_t n = recvfrom(sockfd, buf, sizeof(buf), 0,
                     (struct sockaddr *)&cli_addr, &cli_len);
sendto(sockfd, buf, n, 0,
       (struct sockaddr *)&cli_addr, cli_len);
```

**客户端：**
```c
int sockfd = socket(AF_INET, SOCK_DGRAM, 0);

struct sockaddr_in serv_addr = {
    .sin_family = AF_INET,
    .sin_port = htons(PORT)
};
inet_pton(AF_INET, "127.0.0.1", &serv_addr.sin_addr);

sendto(sockfd, msg, strlen(msg), 0,
       (struct sockaddr *)&serv_addr, sizeof(serv_addr));

ssize_t n = recvfrom(sockfd, buf, sizeof(buf), 0, NULL, NULL);
```

---

## 2. UDP无连接特性

### 2.1 无握手过程

TCP通信需要经历三次握手建立连接、传输数据、四次挥手关闭连接。UDP完全没有这些步骤：

```
TCP流程：                          UDP流程：
客户端        服务器               客户端        服务器
  |--- SYN ---->|                    |             |
  |<-- SYN-ACK -|                    |--- 数据 --->|  (直接发送)
  |--- ACK ---->|                    |<--- 数据 ---|  (直接回复)
  |--- 数据 --->|                    |             |
  |<-- ACK -----|
  ...
  |--- FIN ---->|
  ...
```

**优势：**
- 首包延迟低：无需等待握手完成就可以发送数据
- 资源消耗少：内核无需维护连接状态
- 更简单的服务器设计：一个socket可以同时服务所有客户端

**劣势：**
- 不知道对端是否存在或准备好接收
- 不知道数据是否到达
- 不知道对端是否已关闭

### 2.2 每个数据报独立

UDP中每个数据报都是完全独立的单元：

- **独立路由**：同一"会话"中的不同数据报可能走不同的网络路径
- **独立寻址**：每个 `sendto()` 调用都需要指定目标地址
- **无序列号**：UDP协议本身不对数据报编号
- **无上下文**：服务器收到每个数据报时，不知道它是否属于某个"对话"

```c
/* 每个sendto都需要指定地址——这就是"无连接"的体现 */
sendto(fd, "msg1", 4, 0, (struct sockaddr *)&addr1, len); /* 发给addr1 */
sendto(fd, "msg2", 4, 0, (struct sockaddr *)&addr2, len); /* 发给addr2 */
sendto(fd, "msg3", 4, 0, (struct sockaddr *)&addr1, len); /* 又发给addr1 */
```

### 2.3 对UDP套接字调用connect()

虽然UDP是无连接协议，但Linux允许对UDP套接字调用 `connect()`：

```c
int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
connect(sockfd, (struct sockaddr *)&serv_addr, sizeof(serv_addr));

/* 之后可以使用 send/recv 代替 sendto/recvfrom */
send(sockfd, "hello", 5, 0);     /* 不需要指定地址 */
recv(sockfd, buf, sizeof(buf), 0); /* 只接收来自connect地址的数据 */
```

**connect() 对UDP的效果：**

| 特性 | 未connected | 已connected |
|------|------------|------------|
| 发送方式 | 必须用 `sendto()` 指定地址 | 可用 `send()` / `write()` |
| 接收过滤 | 接收所有到达该端口的数据报 | 只接收来自 `connect` 地址的数据报 |
| ICMP错误 | 异步错误，应用通常收不到 | 可以接收到ICMP错误（如端口不可达） |
| 效率 | 每次 `sendto` 需要临时connect/disconnect | 内核缓存路由信息，效率更高 |

**取消connect：**
```c
struct sockaddr_in unspec = { .sin_family = AF_UNSPEC };
connect(sockfd, (struct sockaddr *)&unspec, sizeof(unspec));
```

**最佳实践：**
- 客户端通常只与一个服务器通信 → 适合使用 `connect()`
- 服务器需要同时与多个客户端通信 → 不应使用 `connect()`
- 需要检测ICMP错误 → 使用 `connect()`

---

## 3. UDP数据报边界

### 3.1 面向消息 vs 面向流

这是UDP和TCP**最重要**的区别之一：

**UDP（面向消息/数据报）：**
```
发送方:                          接收方:
sendto("Hello")     ─────>      recvfrom() → "Hello"      (完整的一条消息)
sendto("World")     ─────>      recvfrom() → "World"      (完整的一条消息)
sendto("!")         ─────>      recvfrom() → "!"          (完整的一条消息)
```

**TCP（面向流）：**
```
发送方:                          接收方:
send("Hello")       ─┐
send("World")       ─┤─────>   recv() → "HelloWorld!"   (可能合并)
send("!")           ─┘         或者:
                               recv() → "He"             (可能拆分)
                               recv() → "lloWorld!"
```

### 3.2 边界保持的意义

UDP保证：
- **一次 `sendto()` 对应一次 `recvfrom()`**
- 不会出现TCP中的"粘包"问题
- 不需要在应用层处理消息分界

这意味着：
```c
/* 发送方连续发送3个不同大小的数据报 */
sendto(fd, buf_100, 100, 0, ...);  /* 100字节 */
sendto(fd, buf_200, 200, 0, ...);  /* 200字节 */
sendto(fd, buf_50,  50,  0, ...);  /* 50字节 */

/* 接收方必须调用3次recvfrom，每次恰好得到一个完整数据报 */
n1 = recvfrom(fd, buf, 1024, 0, ...);  /* n1 = 100 */
n2 = recvfrom(fd, buf, 1024, 0, ...);  /* n2 = 200 */
n3 = recvfrom(fd, buf, 1024, 0, ...);  /* n3 = 50  */
```

### 3.3 数据截断警告

如果接收缓冲区小于数据报大小：
```c
char buf[10];
/* 发送方发了100字节 */
ssize_t n = recvfrom(fd, buf, sizeof(buf), 0, ...);
/* n = 10，但剩余90字节被永久丢弃！ */
```

**检测截断（Linux特有）：**
```c
ssize_t n = recvfrom(fd, buf, sizeof(buf), MSG_TRUNC, ...);
if (n > sizeof(buf)) {
    printf("数据被截断！实际大小: %zd, 缓冲区大小: %zu\n", n, sizeof(buf));
}
```

### 3.4 UDP数据报大小限制

- **理论最大值**：65535 - 20(IP头) - 8(UDP头) = 65507字节
- **实际建议值**：不超过路径MTU（通常1500 - 20 - 8 = 1472字节）
- **超过MTU的处理**：IP层会进行分片，任一分片丢失则整个数据报丢失
- **安全建议**：对于互联网应用，建议数据报不超过512字节（DNS的传统限制）

---

## 4. UDP丢包与乱序

### 4.1 为什么会丢包

UDP丢包可能发生在传输链路的每个环节：

```
发送方应用 → 发送方内核缓冲区 → 网卡 → 交换机 → 路由器 → ... → 接收方网卡 → 接收方内核缓冲区 → 接收方应用
     ①            ②           ③        ④                      ⑤              ⑥
```

**① 发送方内核缓冲区满**
- 发送速率过快，`sendto()` 可能返回 `EAGAIN`（非阻塞模式）
- 或者阻塞等待（阻塞模式），此时应用被挂起

**② 发送方网卡队列满**
- 内核网络栈的发送队列（qdisc）溢出
- 可通过 `netstat -s` 查看丢包统计

**③④ 网络中间设备**
- 路由器/交换机队列溢出（拥塞丢包）
- 链路噪声导致校验和错误
- TTL耗尽
- 防火墙规则丢弃

**⑤ 接收方网卡缓冲区**
- 网卡ring buffer满（中断处理不及时）
- 可通过 `ethtool -S eth0` 查看

**⑥ 接收方内核Socket缓冲区满**
- **最常见的UDP丢包原因**
- 应用程序 `recvfrom()` 不够快
- 默认Socket接收缓冲区较小
- 调整方法：
  ```c
  int buf_size = 4 * 1024 * 1024; /* 4MB */
  setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &buf_size, sizeof(buf_size));
  ```

### 4.2 为什么会乱序

- **多路径路由**：不同数据报走不同路径，到达时间不同
- **IP分片重组**：大数据报分片后可能部分延迟
- **网络设备重排**：某些网络设备可能改变包的顺序
- **局域网中**：乱序很少发生
- **广域网中**：乱序是常见现象

### 4.3 什么时候丢包无所谓

- **实时音视频**：丢失一帧画面不如等待重传更好
- **传感器采样**：丢一个数据点无关紧要，下一个很快就来
- **心跳检测**：偶尔丢一个心跳包不影响判断
- **DNS查询**：丢了就重发一次就好

### 4.4 什么时候丢包很致命

- **文件传输**：丢一个字节都不行
- **金融交易**：每条消息都必须到达
- **配置下发**：必须确保所有节点收到
- **聊天消息**：用户期望每条消息都能送达

### 4.5 监控UDP丢包

```bash
# 查看UDP统计
cat /proc/net/snmp | grep Udp

# 查看socket缓冲区溢出
cat /proc/net/udp

# netstat方式
netstat -su
```

关键指标：`RcvbufErrors`（接收缓冲区溢出次数）、`InErrors`（输入错误次数）

---

## 5. UDP适用场景

### 5.1 DNS（域名系统）

- 查询和响应通常很小（< 512字节）
- 请求-响应模式，天然适合UDP
- 丢包处理简单：超时重发
- 低延迟要求：DNS解析是很多操作的前置步骤
- 注意：DNS over TCP用于区域传输或响应过大（> 512字节时通过TC标志回退到TCP）

### 5.2 视频流（Video Streaming）

- **实时性 > 可靠性**：观看直播时宁可丢帧也不要卡顿
- 典型协议：RTP(Real-time Transport Protocol) 运行在UDP之上
- 应用层通常有自己的丢包补偿：
  - FEC（前向纠错）：发送冗余数据
  - 插值/隐藏：用前后帧推测丢失帧

### 5.3 在线游戏（Online Gaming）

- **延迟是最关键指标**：TCP的重传和拥塞控制会引入不可接受的延迟
- 游戏状态更新频率高（每秒30-60次）
- 丢一个状态包没关系，下一个很快就来
- 很多游戏自己在UDP上实现了：
  - 可靠传输层（重要消息如击杀、装备变更）
  - 不可靠传输层（位置更新、动画状态）

### 5.4 实时音频（Real-time Audio）

- VoIP（如SIP + RTP）
- 延迟要求极高（单向 < 150ms 才能正常对话）
- 丢包可通过：
  - PLC（Packet Loss Concealment）：用算法填充丢失的音频
  - Jitter buffer：用小缓冲区应对乱序
  - Opus等现代编解码器内置抗丢包能力

### 5.5 IoT与传感器数据

- 设备资源有限，无法维护TCP连接
- 数据周期性发送，偶尔丢失可接受
- 协议示例：CoAP（Constrained Application Protocol）运行在UDP上

### 5.6 广播与多播

- TCP是点对点的，无法广播/多播
- UDP天然支持：
  ```c
  /* 广播 */
  int broadcast = 1;
  setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &broadcast, sizeof(broadcast));
  
  /* 多播 */
  struct ip_mreq mreq;
  inet_pton(AF_INET, "239.0.0.1", &mreq.imr_multiaddr);
  mreq.imr_interface.s_addr = htonl(INADDR_ANY);
  setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq));
  ```

### 5.7 场景选择决策树

```
需要传输数据？
├── 需要100%可靠传输？
│   ├── 是 → 考虑TCP（或UDP+应用层可靠性）
│   └── 否 → 继续判断
├── 对延迟非常敏感？
│   ├── 是 → 强烈建议UDP
│   └── 否 → TCP通常更方便
├── 需要广播/多播？
│   ├── 是 → 必须UDP
│   └── 否 → 继续判断
├── 请求-响应模式，消息很小？
│   ├── 是 → UDP很合适（如DNS）
│   └── 否 → TCP可能更简单
└── 需要传输大量有序数据？
    ├── 是 → TCP（或QUIC）
    └── 否 → 根据具体需求判断
```

---

## 6. 简单应用层协议设计

### 6.1 为什么需要应用层协议

UDP只提供了基础的数据报传输能力。要构建真正的应用，我们需要在UDP之上设计应用层协议来：
- **区分消息类型**：请求、响应、通知等
- **关联请求和响应**：哪个回复对应哪个请求
- **传递元数据**：发送者信息、时间戳等
- **版本管理**：协议升级时的兼容性

### 6.2 固定头部 + 可变数据

最常见的协议设计模式：

```
+------------------+------------------+
|   固定长度头部    |   可变长度数据    |
+------------------+------------------+
|  协议信息/控制    |   实际业务数据    |
+------------------+------------------+
```

**示例协议头部设计：**
```c
/* 通用协议头部 — 固定12字节 */
struct protocol_header {
    uint8_t  version;      /* 协议版本号 */
    uint8_t  msg_type;     /* 消息类型 */
    uint16_t seq_num;      /* 序列号 */
    uint32_t timestamp;    /* 时间戳（秒） */
    uint16_t data_len;     /* 数据部分长度 */
    uint16_t checksum;     /* 校验和（可选） */
};

/* 消息类型定义 */
enum msg_type {
    MSG_REQUEST  = 0x01,
    MSG_RESPONSE = 0x02,
    MSG_ACK      = 0x03,
    MSG_HEARTBEAT = 0x04,
    MSG_ERROR    = 0xFF,
};
```

### 6.3 消息类型（Message Types）

良好的消息类型设计原则：
- 使用 `uint8_t` 或 `uint16_t`，留出足够扩展空间
- 将类型分组（如0x01-0x0F为控制消息，0x10-0x1F为业务消息）
- 保留特殊值（如0x00保留，0xFF表示错误）

```c
/* 聊天应用的消息类型示例 */
enum chat_msg_type {
    /* 控制消息 0x01 - 0x0F */
    MSG_JOIN     = 0x01,   /* 加入聊天室 */
    MSG_LEAVE    = 0x02,   /* 离开聊天室 */
    MSG_PING     = 0x03,   /* 心跳 */
    MSG_PONG     = 0x04,   /* 心跳响应 */

    /* 业务消息 0x10 - 0x1F */
    MSG_CHAT     = 0x10,   /* 聊天消息 */
    MSG_PRIVATE  = 0x11,   /* 私聊消息 */
    MSG_BROADCAST= 0x12,   /* 系统广播 */

    /* 响应消息 0xF0 - 0xFF */
    MSG_OK       = 0xF0,   /* 操作成功 */
    MSG_ERR      = 0xFF,   /* 操作失败 */
};
```

### 6.4 序列号（Sequence Numbers）

序列号的作用：
- **请求-响应匹配**：客户端发请求时带上seq，服务器回复时带相同seq
- **去重**：收到重复序列号的消息可以丢弃
- **乱序检测**：如果seq不连续，说明有丢包或乱序
- **可靠性基础**：ACK中携带seq来确认哪个消息已收到

```c
/* 序列号管理 */
static uint16_t g_next_seq = 0;

uint16_t get_next_seq(void) {
    return g_next_seq++;  /* 自然溢出回绕 */
}

/* 序列号比较（处理回绕） */
static inline int seq_after(uint16_t a, uint16_t b) {
    return (int16_t)(a - b) > 0;
}
```

### 6.5 字节序处理

网络协议必须处理字节序问题：

```c
/* 序列化（发送前） */
void pack_header(uint8_t *buf, const struct protocol_header *hdr) {
    buf[0] = hdr->version;
    buf[1] = hdr->msg_type;
    /* 多字节字段必须转换为网络字节序 */
    *(uint16_t *)(buf + 2) = htons(hdr->seq_num);
    *(uint32_t *)(buf + 4) = htonl(hdr->timestamp);
    *(uint16_t *)(buf + 8) = htons(hdr->data_len);
    *(uint16_t *)(buf + 10) = htons(hdr->checksum);
}

/* 反序列化（接收后） */
void unpack_header(const uint8_t *buf, struct protocol_header *hdr) {
    hdr->version  = buf[0];
    hdr->msg_type = buf[1];
    hdr->seq_num  = ntohs(*(uint16_t *)(buf + 2));
    hdr->timestamp = ntohl(*(uint32_t *)(buf + 4));
    hdr->data_len = ntohs(*(uint16_t *)(buf + 8));
    hdr->checksum = ntohs(*(uint16_t *)(buf + 10));
}
```

### 6.6 协议设计最佳实践

1. **版本字段**：第一个字节放版本号，方便未来升级
2. **长度字段**：始终包含数据长度，用于验证和解析
3. **对齐考虑**：头部大小最好是4字节的倍数
4. **魔数/签名**：可选，用于识别协议（如前2字节为0xCAFE）
5. **校验和**：UDP已有校验和，应用层可以再加一层
6. **保留字段**：预留扩展空间，当前置零
7. **最大消息大小**：定义并强制限制，防止缓冲区溢出

---

## 7. 在UDP上实现最简单的可靠性

### 7.1 为什么要在UDP上做可靠性

既然TCP已经是可靠的，为什么还要在UDP上实现可靠性？

- **可控的延迟**：TCP的重传退避可能导致延迟飙升，自定义重传策略可以更激进
- **部分可靠性**：只对重要消息实现可靠传输，不重要的消息允许丢失
- **自定义拥塞控制**：TCP的拥塞控制对某些场景过于保守
- **NAT穿透**：很多NAT穿透技术基于UDP
- **学习目的**：理解可靠传输的原理

### 7.2 ACK机制（确认应答）

最基本的可靠性机制：发送方发出消息后，等待接收方的确认。

```
发送方                    接收方
  |                         |
  |---- [SEQ=1, DATA] ---->|
  |                         |  (处理数据)
  |<--- [ACK=1]       -----|
  |                         |
  |---- [SEQ=2, DATA] ---->|
  |                         |  (处理数据)
  |<--- [ACK=2]       -----|
```

**实现：**
```c
/* 发送可靠消息 */
int reliable_send(int sockfd, const void *data, size_t len,
                  struct sockaddr_in *addr, uint16_t seq) {
    struct protocol_header hdr = {
        .version = 1,
        .msg_type = MSG_REQUEST,
        .seq_num = seq,
        .data_len = len,
    };
    
    /* 组装完整消息：头部 + 数据 */
    uint8_t packet[MAX_PACKET_SIZE];
    pack_header(packet, &hdr);
    memcpy(packet + HEADER_SIZE, data, len);
    
    sendto(sockfd, packet, HEADER_SIZE + len, 0,
           (struct sockaddr *)addr, sizeof(*addr));
    
    /* 等待ACK */
    return wait_for_ack(sockfd, seq, TIMEOUT_MS);
}
```

### 7.3 超时重传

ACK可能丢失，数据可能丢失，都需要重传：

```
发送方                    接收方
  |                         |
  |---- [SEQ=1, DATA] ---->|
  |                     X   |  (数据丢失)
  |                         |
  |  (超时，重传)            |
  |---- [SEQ=1, DATA] ---->|
  |                         |  (处理数据)
  |<--- [ACK=1]       -----|
```

**超时重传实现：**
```c
#define MAX_RETRIES     5
#define INITIAL_TIMEOUT 200  /* 毫秒 */

int reliable_send_with_retry(int sockfd, const void *data, size_t len,
                             struct sockaddr_in *addr, uint16_t seq) {
    int timeout_ms = INITIAL_TIMEOUT;
    
    for (int retry = 0; retry < MAX_RETRIES; retry++) {
        /* 发送数据 */
        send_packet(sockfd, data, len, addr, seq);
        
        /* 等待ACK，带超时 */
        struct pollfd pfd = { .fd = sockfd, .events = POLLIN };
        int ret = poll(&pfd, 1, timeout_ms);
        
        if (ret > 0) {
            /* 收到响应，检查是否是对应的ACK */
            if (receive_and_check_ack(sockfd, seq)) {
                return 0;  /* 成功 */
            }
        }
        
        /* 指数退避：每次超时后等待时间翻倍 */
        timeout_ms *= 2;
        printf("重传 #%d (seq=%u, timeout=%dms)\n", retry + 1, seq, timeout_ms);
    }
    
    return -1;  /* 达到最大重试次数，放弃 */
}
```

### 7.4 序列号在可靠性中的作用

序列号解决三个问题：

**1. 去重（Deduplication）：**
```
发送方                    接收方
  |---- [SEQ=1, DATA] ---->|
  |                         |  (处理数据，发送ACK)
  |<--- [ACK=1]       -X---|  (ACK丢失)
  |                         |
  |---- [SEQ=1, DATA] ---->|  (重传)
  |                         |  (SEQ=1已处理过，丢弃数据，重发ACK)
  |<--- [ACK=1]       -----|
```

```c
/* 接收方去重 */
static uint16_t last_processed_seq = 0;

void on_receive(const struct protocol_header *hdr, const void *data) {
    if (hdr->seq_num <= last_processed_seq) {
        /* 重复消息，重发ACK但不处理数据 */
        send_ack(hdr->seq_num);
        return;
    }
    
    /* 新消息，处理并更新序列号 */
    process_data(data, hdr->data_len);
    last_processed_seq = hdr->seq_num;
    send_ack(hdr->seq_num);
}
```

**2. 乱序检测与重排：**
```c
/* 简单的重排缓冲区 */
#define WINDOW_SIZE 16

struct pending_packet {
    int valid;
    uint16_t seq;
    uint8_t data[MAX_DATA_SIZE];
    size_t data_len;
};

struct reorder_buffer {
    struct pending_packet slots[WINDOW_SIZE];
    uint16_t next_expected_seq;
};

void buffer_or_deliver(struct reorder_buffer *rb,
                       uint16_t seq, const void *data, size_t len) {
    if (seq == rb->next_expected_seq) {
        /* 按序到达，直接交付 */
        deliver_to_app(data, len);
        rb->next_expected_seq++;
        
        /* 检查缓冲区中是否有后续连续的包 */
        while (rb->slots[rb->next_expected_seq % WINDOW_SIZE].valid) {
            int idx = rb->next_expected_seq % WINDOW_SIZE;
            deliver_to_app(rb->slots[idx].data, rb->slots[idx].data_len);
            rb->slots[idx].valid = 0;
            rb->next_expected_seq++;
        }
    } else {
        /* 乱序到达，缓存 */
        int idx = seq % WINDOW_SIZE;
        memcpy(rb->slots[idx].data, data, len);
        rb->slots[idx].data_len = len;
        rb->slots[idx].seq = seq;
        rb->slots[idx].valid = 1;
    }
}
```

**3. 确认匹配：**
```c
/* ACK中携带确认的序列号 */
void send_ack(int sockfd, struct sockaddr_in *addr, uint16_t ack_seq) {
    struct protocol_header ack_hdr = {
        .version = 1,
        .msg_type = MSG_ACK,
        .seq_num = ack_seq,    /* 确认哪个序列号 */
        .data_len = 0,
    };
    
    uint8_t buf[HEADER_SIZE];
    pack_header(buf, &ack_hdr);
    sendto(sockfd, buf, HEADER_SIZE, 0,
           (struct sockaddr *)addr, sizeof(*addr));
}
```

### 7.5 停等协议 vs 滑动窗口

**停等协议（Stop-and-Wait）：** 最简单但效率低
```
发送方                    接收方
  |---- [SEQ=0] --------->|
  |<--- [ACK=0] ----------|  (等ACK才发下一个)
  |---- [SEQ=1] --------->|
  |<--- [ACK=1] ----------|
```
- 优点：实现极其简单
- 缺点：带宽利用率低，大部分时间在等ACK

**滑动窗口（Sliding Window）：** 允许多个未确认数据报
```
发送方                    接收方
  |---- [SEQ=0] --------->|
  |---- [SEQ=1] --------->|  (不等ACK继续发)
  |---- [SEQ=2] --------->|
  |<--- [ACK=0] ----------|
  |---- [SEQ=3] --------->|  (窗口滑动)
  |<--- [ACK=1] ----------|
  |<--- [ACK=2] ----------|
```
- 优点：带宽利用率高
- 缺点：实现复杂（需要重传队列、窗口管理等）

### 7.6 实际项目中的UDP可靠性

实际项目中如果需要UDP可靠性，通常使用成熟的库：
- **KCP**：快速可靠的ARQ实现，被很多游戏使用
- **QUIC**：Google设计的基于UDP的可靠传输协议，HTTP/3的基础
- **ENet**：游戏领域常用的可靠UDP库
- **UDT**：高性能数据传输的可靠UDP库

这些库的核心原理都是本节介绍的：ACK + 超时重传 + 序列号，加上更精细的：
- 自适应超时（RTT估算）
- 拥塞控制
- 流量控制
- 选择性确认（SACK）

---

## 附录：本章实验列表

| 实验编号 | 名称 | 核心知识点 |
|---------|------|-----------|
| 01 | UDP基础回显服务器 | `socket()`, `bind()`, `recvfrom()`, `sendto()` |
| 02 | UDP基础客户端 | `sendto()`, `connect()` on UDP |
| 03 | UDP数据报边界演示 | 消息边界保持，与TCP对比 |
| 04 | UDP聊天室服务器 | 应用层协议设计，多客户端管理 |
| 05 | UDP聊天室客户端 | `select()` 多路复用，协议解析 |
