# 第二课：挥手、TIME_WAIT、CLOSE_WAIT 与 RST

## 原理

四次挥手拆的是两个方向的数据流，不是「一个连接开关」。主动关闭方发 FIN，进入 `FIN_WAIT_1`；对方回 ACK 后它进入 `FIN_WAIT_2`。对方应用也关闭后再发自己的 FIN，主动方回 ACK，进入 `TIME_WAIT`。被动关闭方在收到 FIN 且应用还没 `close()` 时停在 `CLOSE_WAIT`。

Linux 把 2MSL 实现成 `TCP_TIMEWAIT_LEN`，默认 60 秒，不是教科书里的 4 分钟。`TIME_WAIT` 留在主动关闭方，用来吸收迟到的重复报文，并让对端确认最后的 ACK。端口复用：`SO_REUSEADDR` 允许新套接字绑定处于 `TIME_WAIT` 的本地地址；`SO_REUSEPORT` 是多套接字同时监听同一端口，和 `TIME_WAIT` 不是一回事。`tcp_tw_recycle` 已从主线删除。`tcp_tw_reuse` 只在有时间戳、且作为客户端主动重用时有条件打开。

`CLOSE_WAIT` 堆积说明对端已经 FIN，本端应用没有 `close()`。这是应用泄漏，不是内核把连接忘了。

RST 的常见来源：端口没有监听、ACK 落在窗口外、写一个已收到 FIN 的连接（`SIGPIPE` / `EPIPE`）、`SO_LINGER` 把超时设为 0 后 `close()`。RST 不占用 `TIME_WAIT`。同时关闭是两边同时 FIN，两边都可能进入 `TIME_WAIT`。

`close()` 把本端发送方向标成 FIN。`shutdown(SHUT_WR)` 只关写方向，读方向还可以收。阻塞 `read()` 在对端 FIN 之后返回 0。非阻塞读在没有数据时仍是 `EAGAIN`，对端已 FIN 且缓冲读完才返回 0。

性能上，短连接的 `TIME_WAIT` 会占满本地端口（`ip_local_port_range`）。处理办法是让服务端成为主动关闭方的反面：通常让客户端先关，或把连接改成长连接。用 RST 去「清掉」`TIME_WAIT` 会丢掉最后数据的可靠性。

## 调用链

```text
close() / shutdown(SHUT_WR)
  tcp_close() / tcp_shutdown()
    tcp_send_fin()

收到 FIN
  tcp_rcv_state_process()
    被动方进入 CLOSE_WAIT，直到 tcp_close()
    主动方收到对方 FIN 后 tcp_time_wait()
      inet_twsk_alloc()               定时器 TCP_TIMEWAIT_LEN

异常
  tcp_reset() / tcp_v4_send_reset()
```

`ss -tan state time-wait` 和 `state close-wait` 直接对应这两个状态。`nstat TcpExtTCPAbortOnClose` 一类计数能看到异常关闭。

## 实验

```bash
python3 - << 'PY'
import socket, time
srv = socket.socket(); srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", 19081)); srv.listen(1)
cli = socket.socket(); cli.connect(("127.0.0.1", 19081))
conn, _ = srv.accept()
cli.close()
time.sleep(0.2)
print("after client close, server fd still open")
PY
ss -tan state close-wait
ss -tan state time-wait | head
```

客户端先 `close()` 后，服务端已 `accept` 但没关的套接字应是 `CLOSE-WAIT`，客户端是 `TIME-WAIT`。把服务端套接字也关掉，`CLOSE-WAIT` 消失。

再对一个没人听的端口 `connect`，抓包应是 SYN、RST（或 ICMP），`errno` 为 `ECONNREFUSED`。

## 工程拷问

1. 线上 2 万条 `CLOSE-WAIT`，`TIME-WAIT` 很少。你先查应用还是先把 `tcp_tw_reuse` 打开？为什么？
2. 主动关闭方已经进入 `TIME_WAIT`，又用同一四元组立刻 `bind` 失败。`SO_REUSEADDR` 解决的是哪一侧的绑定，它会不会让两条 `ESTABLISHED` 连接共享四元组？

## 修订
