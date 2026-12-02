# 第三课：半连接队列、全连接队列与 SYN Cookie

## 原理

`listen(fd, backlog)` 的 backlog 在现代内核里是全连接队列上限，再和 `net.core.somaxconn` 取较小值，记在 `sk_max_ack_backlog`。已经完成第三次握手、还没被 `accept()` 取走的连接占用 `sk_ack_backlog`。队列满时，新的握手完成不了，客户端会觉得 SYN-ACK 之后没有进展，开始重传。

半连接队列装着只收到 SYN、还在 `SYN_RECV` 的 `request_sock`。上限跟 `net.ipv4.tcp_max_syn_backlog` 有关。队列满时，若 `tcp_syncookies` 开启，内核不保存请求，而把状态编码进 SYN-ACK 的初始序号。第三次 ACK 回来时再把序号解出来重建连接。Cookie 能扛住伪造源地址的 SYN 洪水，代价是丢掉部分 TCP 选项的协商能力，并且要求第三次 ACK 真的到达。

线上：全连接队列满时，抓包仍能看到三次握手，但服务端随后不把连接交给应用，客户端的数据或下一次探测会重传。半连接被丢时，客户端只看到自己的 SYN 重传，没有 SYN-ACK。计数器分得清：`TcpExtListenOverflows` 是全连接队列满，`TcpExtListenDrops` 含更多丢弃，`TcpExtSyncookiesSent` / `TcpExtSyncookiesRecv` 是 Cookie 路径。

`accept()` 慢是应用问题。内核不会因为你忙就无限排队。非阻塞 `accept()` 在队列空时返回 `EAGAIN`，这和队列满不是同一个事件。

性能：每个半连接都是一块 `request_sock`。SYN Cookie 用 CPU 换内存。XDP 可以在驱动里按源地址丢掉明显的垃圾 SYN，让这些包到不了 `tcp_conn_request()`。那是阶段五的事，这一课先把两个队列的计数器读准。

## 调用链

```text
tcp_conn_request()
  若 sk_acceptq_is_full(sk) 且未走 cookie: 丢弃 SYN
  inet_csk_reqsk_queue_hash_add()          半连接
  回 SYN-ACK

第三次 ACK
  tcp_check_req()
    队列仍满则不升级
    tcp_v4_syn_recv_sock()
      inet_csk_complete_hashdance()
      sk_ack_backlog++

accept()
  inet_csk_accept()
    sk_ack_backlog--
```

`ss -ltn` 的 `Send-Q` 在 LISTEN 行上是全连接上限，`Recv-Q` 是当前已完成还没 accept 的数量。这和 ESTAB 行上 Recv-Q/Send-Q 表示接收/发送缓冲积压不同，看状态列再解释数字。

## 实验

```bash
python3 - << 'PY'
import socket, time
s = socket.socket()
s.bind(("127.0.0.1", 19082)); s.listen(1)
clients = []
for i in range(8):
    c = socket.socket(); c.connect(("127.0.0.1", 19082)); clients.append(c)
time.sleep(0.3)
print("listening, not accepting")
PY
ss -ltn 'sport = :19082'
nstat -az | awk '/ListenOverflows|ListenDrops|Syncookies/'
```

`listen(1)` 时，多出来的已完成连接应堆在 Recv-Q，直到超过 backlog。不要在管理口上做 SYN 洪水。本实验只连 `127.0.0.1`。

## 工程拷问

1. `ss` 里 LISTEN 的 Recv-Q 长期等于 Send-Q，CPU 不高。你先加机器还是先看 `accept()` 是否被应用堵住？
2. 打开 SYN Cookie 之后，为什么有的客户端 MSS 或窗口缩放和预期不一致？Cookie 路径上哪些选项还在，哪些可能没了？

## 修订
