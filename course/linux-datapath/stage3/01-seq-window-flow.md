# 第一课：序号、确认与流量控制

## 原理

TCP 是字节流。序号是字节编号，不是报文编号。一段数据占用 `[seq, seq+len)`。ACK 表示「这个序号之前的连续字节都收到了」，不表示报文一份一份对上。窗口是接收方还能再收的字节数，写在 ACK 的 Window 字段里；窗口缩放选项把这个 16 位数左移，否则对端窗口最大只有 65535。

流量控制是接收方保护自己的缓冲：`rcv_wnd` 变小，发送方的 `snd_wnd` 跟着变小，发送停止。这和拥塞窗口不是同一个限制。发送方实际能发的量是拥塞窗口和接收窗口的较小值，再减去已发送未确认的字节。

`send()` 把数据拷进发送缓冲就可能返回，返回值是拷进去的字节数，可以小于请求长度。缓冲满时阻塞 `send()` 睡觉；非阻塞返回 `EAGAIN`。`recv()` 在有连续数据时返回，对端 FIN 且读完返回 0。窗口为 0 时发送方停在坚持定时器，应用仍可能堵在 `send()`。

线上用 `tcpdump -S` 看绝对序号。窗口从大变 0，再由窗口更新 ACK 打开，就是流量控制，不是丢包。丢包时会看到序号回退重传，ACK 停在洞的左沿。

内核接收缓冲是 `sk_rcvbuf`，系统范围是 `tcp_rmem` 三个数：最小、默认、最大。`sk_rmem_alloc` 是当前记账，按 `truesize` 而不是应用看见的字节。发送侧对应 `sk_wmem_queued` 和 `tcp_wmem`。记账超过上限，协议层停止收或让 `send()` 等待 `sk_wq`。

## 调用链

```text
tcp_rcv_established()
  tcp_ack()                         推进 snd_una，释放已确认 skb
  tcp_data_queue()                  按序号插入 ofo 或接收队列
  tcp_select_window()               生成下一次通告窗口

tcp_write_xmit()
  tcp_snd_wnd_test()                接收窗口
  tcp_cwnd_test()                   拥塞窗口
  不能发则 sk_stream_wait_memory()  睡在 sk_wq
```

`ss -tim` 的 `rb` / `tb` 接近这些记账。`Recv-Q` 在 ESTAB 上是还没被应用读走的字节。

## 实验

```bash
python3 - << 'PY'
import socket
s = socket.socket(); s.bind(("127.0.0.1", 19090)); s.listen(1)
s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
c = socket.socket(); c.connect(("127.0.0.1", 19090))
conn, _ = s.accept()
c.send(b"A"*200000)
print("sent without server recv")
PY
ss -tin sport = :19090 or dport = :19090
```

服务端不 `recv`，Recv-Q 上涨，客户端 Send-Q 留下未确认或未发出的数据。窗口应变小。读走之后两边队列下降。

## 工程拷问

1. 带宽很高但 `send()` 经常 `EAGAIN`，丢包率是 0。你先看拥塞窗口还是接收窗口？`ss` 哪一列能分开这两件事？
2. 为什么把 `SO_RCVBUF` 调到很大不能线性提高小包 pps？`truesize` 比应用字节大在哪里？

## 修订
