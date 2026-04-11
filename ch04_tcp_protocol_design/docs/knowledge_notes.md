# 第四章：TCP 粘包问题与应用层协议设计

---

## 1. TCP 为什么会粘包

### 1.1 什么是"粘包"

TCP 是面向**字节流**的协议，它不保留消息边界。发送端调用多次 `send()`，接收端一次
`recv()` 可能读到多条消息拼在一起；反过来，一次 `send()` 的数据也可能被拆成多次
`recv()` 才读完。这就是所谓的"粘包"（sticky packet）问题。

> 严格来说"粘包"不是 TCP 的 bug，而是**字节流语义**的必然结果。

### 1.2 Nagle 算法

Nagle 算法（RFC 896）的核心规则：

- 如果有已发送但**未被确认**（unACKed）的小数据段，则新的小数据段先在发送缓冲区中
  **累积**，等到前一个 ACK 回来或者缓冲区达到 MSS 后再一起发出。
- 目的：减少网络上小报文（tinygram）的数量，提高带宽利用率。

影响：

```
send("Hello")   ──┐
send("World")   ──┤  可能被 Nagle 合并为一个 TCP 段: "HelloWorld"
send("!")        ──┘
```

可以通过 `TCP_NODELAY` 选项关闭 Nagle 算法，但这**不能**解决粘包——因为接收端的
缓冲区仍然会合并数据。

### 1.3 内核发送/接收缓冲区

```
应用层                     内核                         网络
 send() ──> [ 发送缓冲区 ] ──> TCP 分段 ──> ... ──> [ 接收缓冲区 ] ──> recv()
```

- **发送缓冲区**：`send()` 只是把数据拷贝到内核发送缓冲区，何时、分几个段发出由
  内核决定。
- **接收缓冲区**：多个 TCP 段到达后顺序拼接在接收缓冲区中，`recv()` 从中读取任意
  长度的字节，不保留原始段的边界。

### 1.4 MSS 分段

- **MSS**（Maximum Segment Size）通常为 1460 字节（以太网 MTU 1500 − IP 头 20 −
  TCP 头 20）。
- 如果应用层一次 `send()` 的数据大于 MSS，内核会将其**拆分**为多个 TCP 段发送，
  对端可能需要多次 `recv()` 才能读完。

---

## 2. send() 返回值小于期望

### 2.1 现象

```c
char buf[100000];
ssize_t n = send(fd, buf, sizeof(buf), 0);
// n 可能 < 100000！
```

### 2.2 原因

- 内核发送缓冲区**剩余空间**不够容纳全部数据时，`send()` 只拷贝能放下的部分，
  返回实际拷贝的字节数（即 partial write）。
- 对于阻塞 socket，这种情况较少但仍可能发生（例如缓冲区几乎满时被信号中断）。
- 对于非阻塞 socket，这种情况**非常常见**。

### 2.3 正确处理方式

必须用循环确保所有数据都发送完毕：

```c
ssize_t send_n(int fd, const void *buf, size_t n) {
    size_t total = 0;
    const char *p = (const char *)buf;
    while (total < n) {
        ssize_t sent = send(fd, p + total, n - total, 0);
        if (sent < 0) {
            if (errno == EINTR) continue;  // 被信号中断，重试
            return -1;                     // 真正的错误
        }
        total += sent;
    }
    return (ssize_t)total;
}
```

---

## 3. 应用层协议的必要性

### 3.1 TCP 只提供字节流

TCP 保证：
- 字节**有序**到达
- 字节**不丢失**（可靠）
- 字节**不重复**

TCP **不**保证：
- 消息边界（一次 send 对应一次 recv）
- 消息完整性（一次 recv 读到完整的一条消息）

### 3.2 应用层必须自己定义"消息边界"

没有应用层协议，接收端根本不知道：
- 一条消息从哪里开始
- 一条消息在哪里结束
- 当前读到的是一条完整消息还是半条

因此，任何基于 TCP 的应用都需要在字节流之上定义自己的**成帧（framing）协议**。

---

## 4. 三种消息边界方案

### 4.1 固定长度（Fixed Length）

```
[  固定 N 字节  ][  固定 N 字节  ][  固定 N 字节  ]
```

| 优点 | 缺点 |
|------|------|
| 实现最简单 | 浪费带宽（短消息需要填充） |
| 解析无歧义 | 无法传输超过 N 字节的消息 |
| 无需额外头部 | 灵活性差 |

适用场景：消息长度固定或变化很小的场景（如某些传感器数据）。

### 4.2 分隔符（Delimiter）

```
message1\r\nmessage2\r\nmessage3\r\n
```

| 优点 | 缺点 |
|------|------|
| 实现较简单 | 消息体中不能包含分隔符（或需要转义） |
| 可变长度 | 需要扫描每个字节寻找分隔符 |
| 人类可读（如 HTTP 头） | 二进制数据难以处理 |

适用场景：文本协议（HTTP 头部、Redis RESP、SMTP 等）。

### 4.3 长度前缀（Length Prefix）

```
[4字节长度][    payload    ][4字节长度][    payload    ]
```

| 优点 | 缺点 |
|------|------|
| 支持任意二进制数据 | 需要额外的头部开销（通常 2-4 字节） |
| 无需扫描/转义 | 如果长度字段损坏会导致后续帧全部错位 |
| 解析高效，知道要读多少字节 | 需要处理字节序 |

适用场景：大多数二进制协议（protobuf、自定义 RPC、文件传输等）。

> **本章重点采用长度前缀方案。**

---

## 5. 长度前缀方案实现

### 5.1 消息格式

```
+-------------------+-------------------+
|  length (4 bytes) |  payload (N bytes)|
|  network order    |                   |
+-------------------+-------------------+
```

- `length` 字段：4 字节无符号整数，**网络字节序（大端）**，表示 payload 的长度。
- `payload`：实际的消息内容，长度为 `length` 字节。

### 5.2 发送流程

```
1. 计算 payload 长度 len
2. 将 len 转换为网络字节序：net_len = htonl(len)
3. 发送 4 字节的 net_len     ──> send_n(fd, &net_len, 4)
4. 发送 len 字节的 payload   ──> send_n(fd, payload, len)
```

### 5.3 接收流程

```
1. 接收 4 字节头部           ──> recv_n(fd, &net_len, 4)
2. 将 net_len 转为主机序：len = ntohl(net_len)
3. 校验 len <= MAX_PAYLOAD_SIZE（防止恶意/错误的超大长度）
4. 接收 len 字节的 payload   ──> recv_n(fd, buf, len)
```

---

## 6. 字节序在协议头中的应用

### 6.1 为什么需要统一字节序

- **小端（Little-Endian）**：x86/x64 架构，低字节在前
- **大端（Big-Endian）**：网络字节序（Network Byte Order），高字节在前

如果客户端是小端机器，服务器是大端机器，不做转换的话，同一个整数 `0x00000100`
（256）：

```
小端发送：00 01 00 00   →  大端接收解释为：0x00010000 = 65536  ← 错误！
```

### 6.2 标准转换函数

| 函数 | 作用 | 记忆方法 |
|------|------|----------|
| `htons()` | host to network, short (16-bit) | **h**ost **to** **n**etwork **s**hort |
| `htonl()` | host to network, long (32-bit) | **h**ost **to** **n**etwork **l**ong |
| `ntohs()` | network to host, short (16-bit) | **n**etwork **to** **h**ost **s**hort |
| `ntohl()` | network to host, long (32-bit) | **n**etwork **to** **h**ost **l**ong |

### 6.3 规则

> **协议头中的多字节整数，一律使用网络字节序（大端）。**

这是网络编程的金科玉律。无论通信双方是什么架构，只要都按照这个约定，就不会出错。

```c
/* 发送端 */
uint32_t len = htonl(payload_len);   // 转为网络序
send_n(fd, &len, sizeof(len));

/* 接收端 */
uint32_t net_len;
recv_n(fd, &net_len, sizeof(net_len));
uint32_t len = ntohl(net_len);       // 转为主机序
```

---

## 7. recv_n / send_n 封装

### 7.1 为什么需要封装

- `recv()` 和 `send()` 都可能返回**小于请求**的字节数。
- `EINTR`（被信号中断）时应该重试而不是报错。
- 对端关闭连接时 `recv()` 返回 0，需要正确处理。

### 7.2 send_n 实现要点

```c
ssize_t send_n(int fd, const void *buf, size_t n) {
    size_t left = n;
    const char *p = (const char *)buf;
    while (left > 0) {
        ssize_t written = send(fd, p, left, 0);
        if (written < 0) {
            if (errno == EINTR)
                continue;       // 被信号中断，重试
            return -1;          // 其他错误
        }
        p    += written;
        left -= written;
    }
    return (ssize_t)n;          // 全部发送完毕
}
```

关键点：
- 用 `while` 循环直到 `left == 0`
- `EINTR` 时 `continue` 重试
- 返回值 < 0 表示真正的错误
- 成功时返回总共发送的字节数 `n`

### 7.3 recv_n 实现要点

```c
ssize_t recv_n(int fd, void *buf, size_t n) {
    size_t left = n;
    char *p = (char *)buf;
    while (left > 0) {
        ssize_t nread = recv(fd, p, left, 0);
        if (nread < 0) {
            if (errno == EINTR)
                continue;       // 被信号中断，重试
            return -1;          // 其他错误
        }
        if (nread == 0)
            return 0;           // 对端关闭连接
        p    += nread;
        left -= nread;
    }
    return (ssize_t)n;          // 全部接收完毕
}
```

关键点：
- `recv()` 返回 0 表示**对端正常关闭**（FIN），此时应停止接收
- 与 `send_n` 不同，`recv_n` 必须处理连接断开的情况
- 返回值：`n` 表示成功读满，`0` 表示对端断开，`-1` 表示错误

### 7.4 使用示例

```c
/* 发送一条带长度前缀的消息 */
int send_message(int fd, const void *data, uint32_t len) {
    uint32_t net_len = htonl(len);
    if (send_n(fd, &net_len, sizeof(net_len)) < 0)
        return -1;
    if (send_n(fd, data, len) < 0)
        return -1;
    return 0;
}

/* 接收一条带长度前缀的消息 */
int recv_message(int fd, void *buf, uint32_t buf_size, uint32_t *out_len) {
    uint32_t net_len;
    ssize_t ret = recv_n(fd, &net_len, sizeof(net_len));
    if (ret <= 0) return (int)ret;         // 0=断开, -1=错误

    uint32_t len = ntohl(net_len);
    if (len > buf_size) return -1;         // 消息太大，缓冲区放不下

    ret = recv_n(fd, buf, len);
    if (ret <= 0) return (int)ret;

    *out_len = len;
    return 1;                              // 成功收到一条消息
}
```

---

## 总结

| 概念 | 要点 |
|------|------|
| TCP 粘包 | 字节流无边界，Nagle + 缓冲区 + MSS 导致 |
| send() 返回值 | 可能 < 请求长度，必须循环发送 |
| 应用层协议 | 必须自己定义消息边界 |
| 边界方案 | 固定长度 / 分隔符 / 长度前缀 |
| 长度前缀 | 4 字节网络序 + payload，最实用 |
| 字节序 | 协议头一律用网络字节序（大端） |
| send_n/recv_n | 循环 + EINTR + 断连检测 |
