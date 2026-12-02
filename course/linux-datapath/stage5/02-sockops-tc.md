# 第二课：sockops、sk_msg 与 TC BPF

## 原理

同一台机器上的两个套接字，默认仍把数据走完 TCP、IP、回环设备再上来。`sockops` 挂在 cgroup 上，在连接建立时拿到两边的套接字。`BPF_SK_MSG_VERDICT` 程序挂在 `sk_msg` 上，可以在发送路径把数据重定向到另一个套接字，不再经过下层协议栈和回环。Cilium 对本机服务的短路用的就是这条路径。它仍是 TCP 套接字语义，应用不用改 `send()`。

TC BPF 挂在 qdisc 的 clsact 上，分 ingress 和 egress。这时 skb 已经存在。ingress 上的 TC 程序晚于 Native XDP，早于或邻近协议处理，适合改主机上的策略、隧道和记账，不适合作为最便宜的丢弃点。

选择顺序可以记成：还没有 skb 就能决定的事用 Native XDP；已经是 skb、要按流或按路由做的事用 TC；两个本机套接字之间的字节用 sk_msg。

## 调用链

```text
cgroup sockops
  BPF_CGROUP_SOCK_OPS          连接建立时记录套接字

sendmsg
  BPF_SK_MSG_VERDICT
    bpf_msg_redirect_hash()    直接进入对端接收队列

clsact
  sch_handle_ingress() / egress
    tc_classify() -> BPF 程序
```

程序要放在对应 cgroup，只覆盖那个 cgroup 里的进程。挂错 cgroup 会让 SSH 所在的会话也走实验策略。实验时用单独的 cgroup 或 netns。

## 实验

这一课先读地图，不在管理口挂 clsact。确认内核有没有这些附着类型：

```bash
bpftool feature probe kernel 2>/dev/null | awk '/sock_ops|sk_msg|sched_cls|xdp/' 
ls /sys/fs/cgroup | head
```

把输出里存在的附着类型记下来。没有 `sk_msg` 时，短路转发这一课只保留原理，不写一个挂全局的程序。

## 工程拷问

1. 两个容器在同一宿主机上用 TCP 互相打满。软中断很高。为什么 sk_msg 可能比「把 veth MTU 调大」更对症？它省掉了哪一段调用链？
2. 策略是「按目的端口丢弃」，主机只有一张业务网卡。你会放在 TC ingress 还是 Native XDP？写出 skb 是否已经分配。

## 修订
