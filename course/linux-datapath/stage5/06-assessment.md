# 阶段五验收：选择路径，而不是背名词

在实验虚拟机上完成。没有第二张网卡就用 veth，并在答案里写明。

## 要做的事

1. 用一张表比较 Native XDP、TC BPF、sk_msg、DPDK。每一行写：skb 是否已经存在、tcpdump 能否看见、TCP 由谁实现。
2. 在 veth 上挂只返回 PASS 的 XDP，证明 ping 仍通，然后 `xdp off`。把 `bpftool net` 的输出贴上。若环境装不上 clang 或内核不让挂，写出失败的那一行内核消息，并改用阶段一的计数器说明包仍走 `NET_RX`。
3. 回答生产题：每秒 5 万新 TCP 连接、平均响应 2KB、需要 conntrack 审计。你留在 epoll，还是上 XDP，还是上 DPDK？用前面课的成本说明你放弃了哪两条。
4. 写出数据口和 SSH 口的 PCI 或接口名。说明哪一个永远不绑定 VFIO。

## 实验记录

## 修订
