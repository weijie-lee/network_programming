# 第12章 · 高级专题方向

> 本章涵盖四个进阶方向：安全通信、原始套接字与协议分析、序列化与RPC、性能调优与调试。
> 每个方向可独立学习，也可结合前面章节的知识综合实践。

---

## 方向一 · 安全通信

### 1. TLS/SSL 原理

#### 1.1 为什么需要 TLS

普通 TCP 通信是明文传输的，存在以下风险：

| 风险类型 | 说明 |
|----------|------|
| 窃听（Eavesdropping） | 第三方可以抓包查看通信内容 |
| 篡改（Tampering） | 中间人可以修改传输的数据 |
| 伪装（Impersonation） | 无法验证对方是否是真正的服务器 |

TLS（Transport Layer Security）在 TCP 之上提供了**加密**、**完整性校验**和**身份认证**。

#### 1.2 TLS 握手过程

```
客户端                                          服务器
  |                                               |
  |--- ClientHello (支持的密码套件、随机数) ------->|
  |                                               |
  |<-- ServerHello (选择的密码套件、随机数) --------|
  |<-- Certificate (服务器证书) -------------------|
  |<-- ServerHelloDone ----------------------------|
  |                                               |
  |--- ClientKeyExchange (预主密钥，用公钥加密) --->|
  |--- ChangeCipherSpec (切换到加密模式) ---------->|
  |--- Finished (加密的验证数据) ------------------>|
  |                                               |
  |<-- ChangeCipherSpec ---------------------------|
  |<-- Finished -----------------------------------|
  |                                               |
  |===== 此后所有数据均使用对称加密传输 =============|
```

**关键概念：**

- **ClientHello / ServerHello**：协商协议版本和密码套件（如 TLS_AES_256_GCM_SHA384）
- **Certificate**：服务器发送 X.509 证书，客户端验证证书链
- **密钥交换**：通过非对称加密（如 RSA、ECDHE）安全地交换对称密钥
- **对称加密**：握手完成后，使用对称密钥（如 AES）加密所有数据，效率远高于非对称加密

#### 1.3 对称加密 vs 非对称加密

| 特性 | 对称加密 | 非对称加密 |
|------|---------|-----------|
| 密钥 | 一把密钥 | 公钥 + 私钥 |
| 速度 | 快（AES 可硬件加速） | 慢（RSA 运算量大） |
| 典型算法 | AES-128/256, ChaCha20 | RSA-2048, ECDSA |
| 用途 | 数据加密 | 密钥交换、数字签名 |
| TLS 中的角色 | 握手后的数据传输 | 握手阶段的密钥协商 |

#### 1.4 证书与证书链

```
根证书（Root CA）         ← 操作系统/浏览器内置信任
    |
    └── 中间证书（Intermediate CA）
            |
            └── 服务器证书（Server Certificate）
                    - 包含：域名、公钥、有效期
                    - 由中间 CA 签名
```

验证过程：
1. 客户端收到服务器证书
2. 检查证书的签名（用中间 CA 的公钥验证）
3. 检查中间 CA 的签名（用根 CA 的公钥验证）
4. 根 CA 在本地信任列表中 → 信任链建立

### 2. OpenSSL 库基础

#### 2.1 核心对象

```c
/* SSL 上下文 - 全局配置，可被多个连接共享 */
SSL_CTX *ctx = SSL_CTX_new(TLS_server_method());

/* 加载证书和私钥 */
SSL_CTX_use_certificate_file(ctx, "server.crt", SSL_FILETYPE_PEM);
SSL_CTX_use_PrivateKey_file(ctx, "server.key", SSL_FILETYPE_PEM);

/* 创建 SSL 对象 - 对应一个连接 */
SSL *ssl = SSL_new(ctx);

/* 绑定到已有的 socket fd */
SSL_set_fd(ssl, client_fd);

/* 执行 TLS 握手（服务器端） */
SSL_accept(ssl);

/* 加密读写 */
SSL_read(ssl, buf, sizeof(buf));
SSL_write(ssl, response, strlen(response));

/* 清理 */
SSL_shutdown(ssl);
SSL_free(ssl);
SSL_CTX_free(ctx);
```

#### 2.2 初始化（OpenSSL 1.1+ 自动初始化）

```c
/* OpenSSL 1.0.x 需要手动初始化 */
SSL_library_init();
SSL_load_error_strings();
OpenSSL_add_all_algorithms();

/* OpenSSL 1.1+ 以上函数已自动调用，可省略 */
```

#### 2.3 错误处理

```c
int ret = SSL_accept(ssl);
if (ret <= 0) {
    int err = SSL_get_error(ssl, ret);
    switch (err) {
        case SSL_ERROR_WANT_READ:
        case SSL_ERROR_WANT_WRITE:
            /* 非阻塞模式下需要重试 */
            break;
        case SSL_ERROR_SYSCALL:
            perror("SSL_accept");
            break;
        default:
            ERR_print_errors_fp(stderr);
            break;
    }
}
```

### 3. 为 TCP 服务器加 HTTPS

#### 3.1 生成自签名证书

```bash
# 生成私钥
openssl genrsa -out server.key 2048

# 生成自签名证书（有效期 365 天）
openssl req -new -x509 -key server.key -out server.crt -days 365 \
    -subj "/C=CN/ST=Beijing/L=Beijing/O=Test/CN=localhost"

# 查看证书内容
openssl x509 -in server.crt -text -noout
```

#### 3.2 集成步骤

将普通 TCP 服务器改造为 HTTPS 服务器的关键步骤：

```
1. 创建普通 TCP socket 并 bind/listen      （不变）
2. accept 获得 client_fd                    （不变）
3. 创建 SSL_CTX 并加载证书/私钥             （新增）
4. SSL_new + SSL_set_fd(ssl, client_fd)     （新增）
5. SSL_accept(ssl) — 执行 TLS 握手          （新增）
6. 用 SSL_read/SSL_write 替代 read/write    （替换）
7. SSL_shutdown + SSL_free                  （新增）
```

---

## 方向二 · 原始套接字与协议分析

### 1. SOCK_RAW 原始套接字

#### 1.1 什么是原始套接字

普通 socket（SOCK_STREAM / SOCK_DGRAM）由内核自动处理传输层协议头。
原始套接字（SOCK_RAW）允许用户空间程序**直接构造和解析协议头**。

```
应用层      普通 socket        原始 socket
           ↓ 自动加 TCP/UDP头    ↓ 手动构造
传输层     TCP/UDP 头           直接操作
           ↓ 自动加 IP 头        ↓ 可选手动
网络层     IP 头               直接操作
           ↓                    ↓
链路层     Ethernet 头          AF_PACKET 可操作
```

#### 1.2 创建方式

```c
/* 方式一：IP 层原始套接字 - 只操作 IP 层以上 */
int sock = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);   /* ICMP */
int sock = socket(AF_INET, SOCK_RAW, IPPROTO_TCP);    /* TCP */

/* 方式二：链路层原始套接字 - 操作所有层 */
int sock = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));  /* 所有以太网帧 */
int sock = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_IP));   /* 仅 IP 帧 */

/* 启用 IP_HDRINCL：手动构造 IP 头 */
int on = 1;
setsockopt(sock, IPPROTO_IP, IP_HDRINCL, &on, sizeof(on));
```

#### 1.3 权限要求

原始套接字需要特权：
```bash
# 方式一：以 root 运行
sudo ./mini_ping 8.8.8.8

# 方式二：赋予 CAP_NET_RAW 能力
sudo setcap cap_net_raw=eip ./mini_ping
```

### 2. 手工构造 IP/ICMP/TCP 报文

#### 2.1 IP 头部结构（20 字节，无选项）

```
 0                   1                   2                   3
 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|Version|  IHL  |    TOS        |         Total Length          |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|         Identification        |Flags|    Fragment Offset      |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|   TTL         |   Protocol    |       Header Checksum         |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                       Source Address                          |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                    Destination Address                        |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
```

```c
struct iphdr {
    uint8_t  ihl:4, version:4;   /* 注意：小端序中 ihl 在低位 */
    uint8_t  tos;
    uint16_t tot_len;
    uint16_t id;
    uint16_t frag_off;
    uint8_t  ttl;
    uint8_t  protocol;            /* IPPROTO_ICMP=1, TCP=6, UDP=17 */
    uint16_t check;
    uint32_t saddr;
    uint32_t daddr;
};
```

#### 2.2 ICMP 报文结构

```
 0                   1                   2                   3
 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|     Type      |     Code      |          Checksum             |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|         Identifier            |        Sequence Number        |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                         Data (可变长)                          |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
```

- **Echo Request**：Type=8, Code=0
- **Echo Reply**：Type=0, Code=0

#### 2.3 校验和计算

ICMP/IP 校验和算法（RFC 1071）：

```
1. 将数据按 16 位为单位累加
2. 如果数据长度为奇数，最后一个字节补零
3. 将高 16 位的进位加到低 16 位
4. 重复步骤 3 直到高 16 位为 0
5. 取反得到校验和
```

```c
uint16_t checksum(void *data, int len) {
    uint16_t *buf = data;
    uint32_t sum = 0;
    while (len > 1) {
        sum += *buf++;
        len -= 2;
    }
    if (len == 1)
        sum += *(uint8_t *)buf;
    sum = (sum >> 16) + (sum & 0xFFFF);
    sum += (sum >> 16);
    return (uint16_t)(~sum);
}
```

### 3. 简易 ping 实现

实现步骤：

```
1. 创建原始套接字：socket(AF_INET, SOCK_RAW, IPPROTO_ICMP)
2. 构造 ICMP Echo Request 报文
   - Type = 8, Code = 0
   - 设置 Identifier（通常用 PID）
   - 递增 Sequence Number
   - 填充 payload（可嵌入发送时间戳）
   - 计算校验和
3. sendto() 发送到目标地址
4. recvfrom() 接收响应
5. 解析 IP 头 + ICMP 头
6. 校验 Type=0（Echo Reply）且 Identifier 匹配
7. 计算 RTT = 接收时间 - 发送时间
8. 统计输出：发送数、接收数、丢包率、RTT min/avg/max
```

### 4. 简易抓包工具

#### 4.1 抓包原理

```c
/* 创建链路层原始套接字 - 接收所有以太网帧 */
int sock = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));

/* 开启混杂模式（可选，用于接收非本机目的的包） */
struct ifreq ifr;
strncpy(ifr.ifr_name, "eth0", IFNAMSIZ);
ioctl(sock, SIOCGIFFLAGS, &ifr);
ifr.ifr_flags |= IFF_PROMISC;
ioctl(sock, SIOCSIFFLAGS, &ifr);
```

#### 4.2 报文解析层次

```
收到的数据：
+------------------+----------------+------------------+----------+
| Ethernet Header  |   IP Header    | TCP/UDP/ICMP Hdr | Payload  |
| (14 bytes)       | (20+ bytes)    | (可变)            | (可变)    |
+------------------+----------------+------------------+----------+

解析顺序：
1. 以太网头：src MAC, dst MAC, EtherType (0x0800=IP)
2. IP 头：版本、IHL、总长度、协议、源/目 IP
3. 根据协议字段解析传输层：
   - TCP(6)：源/目端口、标志位（SYN/ACK/FIN/RST）、序列号
   - UDP(17)：源/目端口、长度
   - ICMP(1)：类型、代码
```

---

## 方向三 · 序列化与 RPC

### 1. 序列化的必要性

#### 1.1 为什么不能直接发送 struct

```c
struct message {
    int32_t  id;
    char     name[32];
    double   score;
};
/* 直接 send(&msg, sizeof(msg)) 的问题 */
```

| 问题 | 说明 |
|------|------|
| 字节序 | x86 是小端序，网络通常用大端序；对端可能是不同架构 |
| 对齐与填充 | 编译器可能在字段之间插入填充字节，不同编译器/平台填充不同 |
| 指针失效 | struct 中的指针在对端无意义 |
| 版本兼容 | 增减字段后，旧版本无法解析新格式 |
| 跨语言 | 其他语言无法理解 C struct 的内存布局 |

#### 1.2 常见序列化方案对比

| 方案 | 优点 | 缺点 | 适用场景 |
|------|------|------|---------|
| JSON | 人类可读，通用 | 体积大，解析慢 | Web API, 配置文件 |
| TLV | 简单，可扩展 | 需自行实现 | 嵌入式协议，自定义协议 |
| Protobuf | 高效，跨语言，向后兼容 | 需要代码生成工具 | 微服务 RPC，高性能场景 |
| MessagePack | 紧凑，兼容 JSON 数据模型 | 不如 Protobuf 普及 | 缓存，日志 |

### 2. TLV 编码

#### 2.1 TLV 格式

```
+--------+--------+------------------+
| Type   | Length | Value            |
| 2 bytes| 2 bytes| Length bytes      |
+--------+--------+------------------+

Type:   字段类型标识（网络字节序）
Length: Value 的长度（网络字节序）
Value:  实际数据
```

#### 2.2 编码规则

```
多个 TLV 连续排列：
+------+------+-------+------+------+-------+------+------+-------+
| T1   | L1   | V1    | T2   | L2   | V2    | T3   | L3   | V3    |
+------+------+-------+------+------+-------+------+------+-------+

优点：
- 顺序无关：解码时按 Type 识别字段
- 可扩展：新增 Type 不影响旧解码器（跳过未知 Type）
- 简单：无需 schema 或代码生成
```

#### 2.3 示例

```
编码 { user_id=1001, name="Alice" }:

Type=0x0001 (user_id), Length=4, Value=0x000003E9
Type=0x0002 (name),    Length=5, Value="Alice"

二进制：
00 01 00 04 00 00 03 E9  00 02 00 05 41 6C 69 63 65
```

### 3. Protobuf 概念

#### 3.1 .proto 文件定义

```protobuf
syntax = "proto3";

message Person {
    int32  id    = 1;    /* 字段编号，不是值 */
    string name  = 2;
    string email = 3;
}

message AddressBook {
    repeated Person people = 1;
}
```

#### 3.2 工作流程

```
1. 编写 .proto 文件
2. 使用 protoc 编译器生成代码：
   protoc --c_out=. person.proto       # C 语言（需要 protobuf-c）
   protoc --python_out=. person.proto  # Python
3. 在代码中使用生成的序列化/反序列化函数
```

#### 3.3 Protobuf-C 使用

```c
/* 序列化 */
Person msg = PERSON__INIT;
msg.id = 1001;
msg.name = "Alice";
size_t len = person__get_packed_size(&msg);
uint8_t *buf = malloc(len);
person__pack(&msg, buf);

/* 反序列化 */
Person *msg2 = person__unpack(NULL, len, buf);
printf("id=%d, name=%s\n", msg2->id, msg2->name);
person__free_unpacked(msg2, NULL);
```

### 4. 极简 RPC 框架思路

#### 4.1 RPC 的本质

```
客户端                          网络                         服务器
  |                              |                            |
  | result = add(3, 5)           |                            |
  |     ↓                        |                            |
  | [客户端 Stub]                |                            |
  |  序列化：func_id=1,          |                            |
  |  args={3, 5}                 |                            |
  |     ↓                        |                            |
  |  send(serialized_request) ---|---> recv()                 |
  |                              |      ↓                     |
  |                              |  [服务器 Stub]             |
  |                              |   反序列化请求              |
  |                              |   查找 func_id=1 → add()  |
  |                              |   调用 add(3, 5) = 8       |
  |                              |   序列化响应：result=8      |
  |                              |      ↓                     |
  |  recv() <--------------------|--- send(serialized_resp)   |
  |     ↓                        |                            |
  | [客户端 Stub]                |                            |
  |  反序列化：result=8          |                            |
  |     ↓                        |                            |
  | return 8                     |                            |
```

#### 4.2 协议设计

```
RPC 请求格式：
+------------+------------+------------+-----------+
| Total Len  | Function ID| Request ID | Payload   |
| 4 bytes    | 4 bytes    | 4 bytes    | 变长       |
+------------+------------+------------+-----------+

RPC 响应格式：
+------------+------------+------------+-----------+
| Total Len  | Request ID | Status     | Payload   |
| 4 bytes    | 4 bytes    | 4 bytes    | 变长       |
+------------+------------+------------+-----------+

Total Len：整个消息的长度（不含自身），用于 TCP 粘包处理
Status：0 = 成功，非0 = 错误码
```

#### 4.3 实现要点

1. **长度前缀协议**：先发 4 字节长度，再发数据，解决 TCP 粘包
2. **函数注册表**：服务器维护 `function_id → handler_function` 的映射表
3. **Stub 生成**：为每个函数生成客户端 stub（序列化参数 + 发送 + 接收 + 反序列化结果）
4. **错误处理**：超时、连接断开、未知函数 ID

---

## 方向四 · 性能调优与调试

### 1. tcpdump 使用

#### 1.1 常用命令

```bash
# 基本抓包
tcpdump -i eth0                          # 指定网卡
tcpdump -i any                           # 所有网卡
tcpdump -c 100                           # 抓 100 个包后停止
tcpdump -w capture.pcap                  # 保存到 pcap 文件
tcpdump -r capture.pcap                  # 读取 pcap 文件

# 常用过滤器
tcpdump host 192.168.1.100               # 指定主机
tcpdump src host 10.0.0.1                # 源地址
tcpdump dst host 10.0.0.1                # 目的地址
tcpdump port 80                          # 指定端口
tcpdump src port 8080                    # 源端口
tcpdump tcp                              # 仅 TCP
tcpdump udp                              # 仅 UDP
tcpdump icmp                             # 仅 ICMP

# 组合过滤
tcpdump 'tcp port 80 and host 192.168.1.1'
tcpdump 'tcp[tcpflags] & tcp-syn != 0'   # SYN 包
tcpdump 'tcp[tcpflags] & tcp-rst != 0'   # RST 包

# 详细输出
tcpdump -v                                # 详细
tcpdump -vv                               # 更详细
tcpdump -X                                # 十六进制 + ASCII
tcpdump -A                                # ASCII
tcpdump -nn                               # 不解析域名和端口名
```

#### 1.2 输出格式解读

```
14:30:15.123456 IP 192.168.1.100.54321 > 93.184.216.34.80: Flags [S], seq 1234567, win 65535, length 0
│           │       │              │        │          │     │        │
│           │       │              │        │          │     │        └─ 数据长度
│           │       │              │        │          │     └─ 窗口大小
│           │       │              │        │          └─ 序列号
│           │       │              │        └─ TCP 标志
│           │       │              └─ 目的 IP:端口
│           │       └─ 源 IP:端口
│           └─ 协议
└─ 时间戳

TCP 标志：
[S]  = SYN
[S.] = SYN-ACK
[.]  = ACK
[P.] = PSH-ACK
[F.] = FIN-ACK
[R]  = RST
```

### 2. Wireshark

#### 2.1 基本用法

```
1. 打开 pcap 文件：File → Open → 选择 tcpdump 保存的 .pcap
2. 显示过滤器（与 tcpdump 语法不同）：
   - ip.addr == 192.168.1.100
   - tcp.port == 80
   - http
   - tcp.flags.syn == 1
   - frame.len > 1000

3. 右键某个包 → Follow → TCP Stream
   - 以文本方式显示完整的 TCP 会话
   - 红色 = 客户端发送，蓝色 = 服务器发送

4. Statistics → Conversations → TCP
   - 查看所有 TCP 连接的统计信息

5. Statistics → IO Graph
   - 可视化流量随时间的变化
```

#### 2.2 分析 HTTP 会话

```
1. 过滤：http
2. 找到 HTTP GET 请求
3. 右键 → Follow → TCP Stream
4. 可以看到完整的请求和响应头、响应体
5. 分析连接复用（HTTP/1.1 Keep-Alive）、压缩（Content-Encoding: gzip）等
```

### 3. netstat / ss

#### 3.1 ss（推荐，更快）

```bash
# 查看所有 TCP 连接
ss -t -a

# 查看监听的端口
ss -tlnp
# -t: TCP  -l: listening  -n: 数字  -p: 进程信息

# 查看连接状态统计
ss -s

# 按状态过滤
ss state established
ss state time-wait
ss state close-wait

# 按端口过滤
ss -t dst :80
ss -t src :8080

# 查看 socket 内部信息（发送/接收缓冲区、拥塞窗口等）
ss -ti
```

#### 3.2 连接状态含义

```
LISTEN      → 服务器等待连接
SYN-SENT    → 客户端已发 SYN
SYN-RECV    → 服务器已收 SYN，已发 SYN-ACK
ESTABLISHED → 连接已建立
FIN-WAIT-1  → 主动关闭方已发 FIN
FIN-WAIT-2  → 主动关闭方收到对方 ACK
TIME-WAIT   → 等待 2MSL 后关闭（正常）
CLOSE-WAIT  → 被动关闭方收到 FIN（应尽快 close）
LAST-ACK    → 被动关闭方已发 FIN
CLOSING     → 双方同时关闭（罕见）
```

> **注意**：大量 CLOSE_WAIT 通常意味着程序没有正确 close() socket。
> 大量 TIME_WAIT 在高并发短连接场景下正常，可通过 `SO_REUSEADDR` 缓解。

### 4. strace

#### 4.1 基本用法

```bash
# 跟踪程序的所有系统调用
strace ./my_server

# 只跟踪网络相关的系统调用
strace -e trace=network ./my_server

# 跟踪特定的系统调用
strace -e trace=read,write,sendto,recvfrom ./my_server

# 附加到运行中的进程
strace -p <PID>

# 显示时间戳
strace -t ./my_server        # 精确到秒
strace -tt ./my_server       # 精确到微秒
strace -T ./my_server        # 显示每个调用的耗时

# 跟踪子进程
strace -f ./my_server

# 统计系统调用次数和时间
strace -c ./my_server
```

#### 4.2 输出解读

```
socket(AF_INET, SOCK_STREAM, IPPROTO_TCP) = 3
│                                           │
│                                           └─ 返回值（fd=3）
└─ 系统调用名 + 参数

bind(3, {sa_family=AF_INET, sin_port=htons(8080), sin_addr=inet_addr("0.0.0.0")}, 16) = 0

listen(3, 128) = 0

accept(3, {sa_family=AF_INET, sin_port=htons(54321), sin_addr=inet_addr("127.0.0.1")}, [16]) = 4
                                                                                                │
                                                                                         新连接 fd=4

read(4, "GET / HTTP/1.1\r\nHost: localhost\r\n...", 4096) = 78
                                                              │
                                                         读取了 78 字节
```

#### 4.3 典型调试场景

| 场景 | strace 命令 |
|------|------------|
| 程序启动后卡住 | `strace -p PID` 查看阻塞在哪个系统调用 |
| 连接超时 | `strace -e connect -T` 查看 connect 耗时 |
| 数据传输异常 | `strace -e read,write -x` 查看收发的数据 |
| 端口绑定失败 | `strace -e bind` 查看 bind 的返回值 |

### 5. perf

#### 5.1 基本性能分析

```bash
# 统计程序的性能计数器
perf stat ./my_server

# 输出示例：
# 1,234,567,890  cycles
#   345,678,901  instructions   # IPC = 0.28
#    12,345,678  cache-misses
#        56,789  page-faults

# 采样分析 - 找出 CPU 热点
perf record -g ./my_server     # 记录（-g 包含调用栈）
perf report                    # 查看报告

# 附加到运行中的进程
perf record -p <PID> -g -- sleep 10
perf report
```

#### 5.2 热点分析

```
perf report 输出示例：

Overhead  Command     Shared Object        Symbol
  35.20%  my_server   my_server            [.] parse_http_request
  22.10%  my_server   libc.so.6            [.] memcpy
  15.30%  my_server   my_server            [.] handle_client
   8.50%  my_server   [kernel.kallsyms]    [k] tcp_sendmsg
   ...

解读：
- parse_http_request 占 35.2% CPU → 首先优化的目标
- memcpy 占 22.1% → 可能有大量不必要的内存拷贝
- 内核函数 tcp_sendmsg 占 8.5% → 发送数据的开销
```

#### 5.3 网络程序常见优化方向

| 问题 | 诊断工具 | 优化方向 |
|------|---------|---------|
| CPU 热点 | perf | 优化热点函数算法 |
| 大量系统调用 | strace -c | 减少 read/write 次数（批量化） |
| 大量小包 | tcpdump | 使用 Nagle 算法或手动合并 |
| 连接建立慢 | strace -T | 连接池复用 |
| 大量 TIME_WAIT | ss -s | SO_REUSEADDR, 长连接 |
| 内存拷贝过多 | perf | 零拷贝（sendfile, splice） |
| 上下文切换 | perf stat | 使用 epoll, 减少线程数 |

---

## 总结

| 方向 | 核心技能 | 对应工具/API |
|------|---------|-------------|
| 安全通信 | TLS 握手、证书管理 | OpenSSL, openssl 命令行 |
| 原始套接字 | 协议分析、手工构包 | SOCK_RAW, AF_PACKET |
| 序列化与 RPC | 跨平台数据交换 | TLV, Protobuf, 自建 RPC |
| 性能调优 | 定位瓶颈、优化 | tcpdump, ss, strace, perf |

这四个方向覆盖了网络编程从**安全**、**底层**、**架构**到**运维**的完整视角，
掌握后可以应对绝大多数实际工程中的网络问题。
