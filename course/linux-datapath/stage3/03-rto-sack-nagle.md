# 第三课：RTO、SACK、Nagle 与延迟 ACK

## 原理

超时重传（RTO）是最后手段。RTO 从 SRTT 和方差算，下限约 200ms，超时后序号从 `snd_una` 重传，窗口进入 `Loss`。快速重传不看这个定时器：收到三个重复 ACK（或 SACK 标出的洞）就重传丢失的那段，进入 `Recovery`。

SACK 选项告诉发送方「哪些不连续的块已经到了」，这样恢复期只补洞，不把后面已经到达的字节再传一遍。没有 SACK 时，进入恢复往往要重传洞之后的一大段。

Nagle 算法把小发送攒成更大的段：已有未确认数据时，不足一个 MSS 的新 `send()` 先等。延迟 ACK 则让接收方等一会儿，看能不能捎上数据或第二个段再确认。两者叠在一起时，请求-响应式小包会多等一个延迟 ACK 定时器（常常几十到 200 毫秒）。`TCP_NODELAY` 关掉 Nagle。接收方延迟 ACK 仍在，但没有「等对端把小包攒大」这一环，交互延迟会下来。

`TCP_CORK` 是另一头：故意攒到 `uncork` 或定时器，用来把头部和正文合成一次写。它和 `TCP_NODELAY` 不要同时当成「更快」的开关。

`tcpdump` 里，Nagle 表现为多个小 `send()` 合成一个较大的 PSH 段。延迟 ACK 表现为 ACK 不是每个数据段都立刻出现。快速重传表现为重复 ACK 之后立刻出现一个更早序号的数据段，时差远小于 RTO。

## 调用链

```text
tcp_write_xmit()
  tcp_nagle_test()
tcp_ack()
  tcp_clean_rtx_queue()
  重复 ACK -> tcp_fastretrans_alert()
    tcp_xmit_retransmit_queue()     SACK 决定补哪一段
超时
  tcp_retransmit_timer()
```

`ss -tin` 的 `bytes_retrans`、`retrans` 和 `sack` 块能对上。`nstat TcpExtTCPLossProbes TcpExtTCPFastRetrans TcpExtTCPTimeouts` 分开尾丢包探测、快速重传和超时。

## 实验

```bash
python3 - << 'PY'
import socket, time
s = socket.socket(); s.bind(("127.0.0.1", 19091)); s.listen(1)
c = socket.socket(); c.connect(("127.0.0.1", 19091))
conn, _ = s.accept()
for i in range(5):
    c.send(b"x")
    time.sleep(0.05)
conn.recv(16)
c.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
for i in range(5):
    c.send(b"y")
PY
```

在 `lo` 上抓包对比打开 `TCP_NODELAY` 前后，五个单字节是合成一段还是五段。回环上延迟不明显时，以段的个数为准，不要用墙钟毫秒下结论。

## 工程拷问

1. 一个每请求 20 字节的 RPC，p99 多出约 40ms，丢包率为 0。你先关 Nagle 还是先查 RTO？怎样用一次抓包证明是延迟 ACK 而不是重传？
2. 快速重传已经发生，RTO 仍然触发。SACK 没有打开时，恢复期多传了哪些字节？

## 修订
