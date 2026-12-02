# 第一课：三次握手与状态机

## 原理

TCP 用三次握手（RFC 793）把两边的初始序号和接收窗口对齐，并确认对方有意建立连接。报文只看 Flags、Sequence、Acknowledgment 和选项。

1. 客户端发 SYN，`seq = ISN_c`，不带应用数据。状态从 `CLOSED` 到 `SYN_SENT`。
2. 服务端在 `LISTEN` 上回复 SYN-ACK，`seq = ISN_s`，`ack = ISN_c + 1`。这条连接还在请求队列里，状态是 `SYN_RECV`，还没有被 `accept()` 取走。
3. 客户端发 ACK，`seq = ISN_c + 1`，`ack = ISN_s + 1`，进入 `ESTABLISHED`。服务端收到后也进入 `ESTABLISHED`，并挂到全连接队列。

同时打开是两边同时发 SYN，各自回 SYN-ACK，没有「客户端/服务端」之分，状态同样能到 `ESTABLISHED`。常见选项是 MSS、窗口缩放、SACK Permitted、时间戳。MSS 按本端出口 MTU 计算，不是路径 MTU。

`connect()` 在阻塞模式下要等到自己发出的 ACK 被对方状态机接受，或超时/RST。非阻塞 `connect()` 立刻返回 `EINPROGRESS`；完成看套接字变为可写，再用 `getsockopt(SO_ERROR)` 读 0 或 `ECONNREFUSED`。`listen()` 只创建监听套接字。`accept()` 从全连接队列取已经 `ESTABLISHED` 的子套接字；队列空时阻塞，非阻塞返回 `EAGAIN`。

握手至少 1 个 RTT。内核路径上每个 SYN 都要分配 `request_sock`。这是阶段五想绕开的成本之一：用户态协议栈自己完成这三步，不再进 `tcp_v4_rcv()`。

## 调用链

```text
客户端 connect()
  tcp_v4_connect()
    tcp_connect() -> tcp_transmit_skb()     发送 SYN

服务端
  tcp_v4_rcv()
    tcp_v4_do_rcv()
      LISTEN: tcp_rcv_state_process()
        tcp_conn_request()                分配 request_sock，回 SYN-ACK
      SYN_RECV: tcp_check_req()
        tcp_v4_syn_recv_sock()            第三次 ACK 之后变成全连接

accept()
  inet_csk_accept()                       从 accept queue 摘下 sock
```

`struct tcp_sock` 里看 `snd_nxt`、`rcv_nxt`、`snd_una`。监听套接字仍是 `struct inet_connection_sock`，半连接挂在 `icsk_accept_queue` 的请求哈希里。`ss -tan` 的状态名和内核枚举一一对应。

## 实验

```bash
sudo tcpdump -ni lo -S 'tcp port 19080' &
python3 - << 'PY'
import socket
s = socket.socket(); s.bind(("127.0.0.1", 19080)); s.listen(16)
c = socket.socket(); c.connect(("127.0.0.1", 19080))
print("client", c.getsockname())
print(s.accept()[0].getpeername())
PY
ss -tan sport = :19080 or dport = :19080
```

抓包里应看到 SYN、SYN-ACK、ACK 三帧，Seq/Ack 用绝对序号（`-S`）。把第三帧的 Ack 和 SYN-ACK 的 Seq+1 对上。

## 工程拷问

1. 非阻塞 `connect()` 返回 `EINPROGRESS` 之后，为什么要等可写而不是可读？`SO_ERROR` 里的 `ECONNREFUSED` 和超时在报文上分别长什么样？
2. 只抓到 SYN 和 SYN-ACK，没有第三次 ACK。服务端 `ss` 里这条连接更可能停在 `SYN-RECV` 还是 `ESTAB`？

## 修订
