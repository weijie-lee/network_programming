# 阶段一验收：定位「包在进协议栈之前死掉」

目标：写一个 UDP 发送程序，在 veth 上分别制造邻居失败和 qdisc 溢出，用计数器证明两种丢包不在同一层。不改管理口。

## 要做的事

1. 用 [labs/udp_blast.c](../labs/udp_blast.c) 向 `10.200.0.2:9` 发 5 万个 64 字节数据报。邻居正常、qdisc 为 `fq_codel` 时，`nstat` 与 qdisc dropped 都不应作为主要丢包点。记下 `tcpdump` 里第一帧的源 MAC、目的 MAC、EtherType。
2. `ip neigh flush` 之后把 lab 侧接口 down 掉，再发 1000 个包。用 `ip neigh` 证明状态走到 `FAILED`，并说明这些 skb 死在 `arp_queue`，不是死在 qdisc。
3. 恢复邻居，把 veth 根 qdisc 换成 `pfifo limit 10`，再发 5 万个 1200 字节数据报。用 `tc -s qdisc` 的 dropped 证明丢在排队规则。同时读 `/proc/net/softnet_stat`，说明 time squeeze 这一列为什么不是这次丢包的证据。
4. 写一段话回答：若这是物理网卡且 `ethtool -S` 的 `rx_dropped` 增加、`softnet_stat` 丢包列为 0、qdisc dropped 为 0，包死在 DMA 环还是死在 `ip_rcv()`？

## 通过标准

- 三段实验的前后计数器差值写在本文件「实验记录」。
- 能口头指出 `eth_type_trans()` 之后 `skb->data` 的位置。
- 不把 `lo` 上的实验当成网卡 DMA 路径。

## 实验记录

（把命令输出贴在下面，学习时覆盖这一节。）

## 修订
