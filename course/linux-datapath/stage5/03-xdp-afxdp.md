# 第三课：XDP 与 AF_XDP

## 原理

XDP 在驱动收包路径上看帧。三种模式：

- Offload：程序在网卡固件里，少见，依赖特定硬件。
- Native：驱动支持时跑在 poll 里，对象是 `xdp_buff`，还没有 skb。
- Generic：驱动不支持时，`do_xdp_generic()` 从已经分配的 skb 模拟，最慢，但任何网卡都能用来学习。

`xdp_md` 是字节码看到的上下文，`xdp_buff` 是内核结构。两者都只描述一段已在内存里的帧：`data` 到 `data_end`。没有 `sk_buff` 的头房间管理、没有路由、没有 conntrack。

动作：

| 动作 | 效果 |
| --- | --- |
| `XDP_DROP` | 页还回环，tcpdump 看不到 |
| `XDP_TX` | 从同一张网卡发回去 |
| `XDP_REDIRECT` | 交给另一张网卡或一个 AF_XDP 套接字 |
| `XDP_PASS` | 继续分配 skb，走正常协议栈 |
| `XDP_ABORTED` | 程序出错，等价于丢弃并计数 |

AF_XDP 把帧零拷贝到用户态的 UMEM。内核 TCP 不参与。应用自己解析以太网头。需要 `XDP_REDIRECT` 到 `xskmap`，并且用户态忙等，否则环会满。

实验机如果只有一张上网网卡，用 veth 的 Native 或 Generic 模式。不要把 SSH 的接口设成默认 DROP。

## 调用链

```text
驱动 poll
  bpf_prog_run_xdp(xdp_buff)
    XDP_PASS -> build_skb() -> netif_receive_skb()
    XDP_DROP -> 回收页
    XDP_REDIRECT -> xdp_do_redirect()
      若目标是 xsk -> 填 AF_XDP 环

Generic
  __netif_receive_skb_core()
    do_xdp_generic()
```

`ip link set dev veth-h xdp obj prog.o sec xdp` 能挂载。`bpftool net` 显示模式是 native 还是 generic。

## 实验

在 veth 上挂一个只做 `XDP_PASS` 的程序，确认 ping 仍通，然后卸下。程序必须有界，并且默认动作是 PASS。下面是意图，不是让你对管理口执行：

```bash
# clang -O2 -g -target bpf -c pass.c -o pass.o
# sudo ip link set dev veth-h xdp obj pass.o sec xdp
# ping -c 1 10.201.0.2
# sudo ip link set dev veth-h xdp off
# bpftool net show dev veth-h
```

若内核拒绝 native，再显式用 generic，并在笔记里写明多了一次 skb 分配。

最小的 PASS 程序只需要一个 SEC("xdp") 函数返回 `XDP_PASS`。把它放在实验目录里自己编译，不要从不可信网址拷贝大段加载器。

## 工程拷问

1. 同样是丢弃 UDP/53 的洪水，Generic XDP 和 Native XDP 的成本差在哪一步？tcpdump 分别看不看得到？
2. AF_XDP 已经把帧交到用户态。你还需要不需要 conntrack 才能把包转发给另一个网卡？谁来做邻居解析？

## 修订
