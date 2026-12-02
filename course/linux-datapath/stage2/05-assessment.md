# 阶段二验收：队列满和 CLOSE_WAIT

在 `127.0.0.1` 上完成，不要对公网地址发 SYN。

## 要做的事

1. 用阻塞 `listen(1)` 的服务端接受连接但不 `accept` 超过 backlog 的客户端。用 `ss -ltn` 写出 Recv-Q 和 Send-Q，并说明这两个数在 LISTEN 行上的含义。
2. 抓一次完整三次握手，标出三帧的 Flags、Seq、Ack。第三帧 Ack 必须等于 SYN-ACK 的 Seq 加 1。
3. 客户端 `close()` 而服务端不关，用 `ss` 证明服务端是 `CLOSE-WAIT`、客户端是 `TIME-WAIT`。写出应用该调用的系统调用。
4. 读 `nstat` 里的 `ListenOverflows`。若仍是 0，把 backlog 打满后再读一次，解释为什么第一次可能是 0。

## 通过标准

三段 `ss` 输出和一段 tcpdump 贴在下面。能指出 `accept()` 取走的是全连接队列，不是半连接队列。

## 实验记录

## 修订
