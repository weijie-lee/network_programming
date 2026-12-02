# 阶段四验收：给一次丢包分层

## 要做的事

1. 画一条从 virtio/veth 到 `accept()` 的路径，标出 XDP、qdisc、conntrack、全连接队列各自的计数器名字。
2. 在实验 netns 里做一次邻居失败和一次 qdisc 丢包（沿用阶段一的方法）。两份计数器不能是同一个文件。
3. 说明 tcpdump 能看见将被 iptables INPUT 丢掉的包，看不见 Native XDP_DROP。用钩子顺序写三行，不需要真的去挂一个会弄断 SSH 的 XDP 程序。
4. 列出当前机器的 `netdev_budget`、`somaxconn`、`tcp_max_syn_backlog`。每个参数写它在源码路径上卡住的对象。

## 实验记录

## 修订
