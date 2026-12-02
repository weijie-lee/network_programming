# 第一课：Netfilter、连接跟踪与 NAT

## 原理

Netfilter 在协议栈上留了五个 IPv4 钩子，包按路径只经过其中几个：

| 钩子 | 谁会走到 |
| --- | --- |
| `NF_INET_PRE_ROUTING` | 从网卡进来、还没查路由 |
| `NF_INET_LOCAL_IN` | 路由结果是本机 |
| `NF_INET_FORWARD` | 路由结果是转发 |
| `NF_INET_LOCAL_OUT` | 本机发出 |
| `NF_INET_POST_ROUTING` | 即将交给二层 |

iptables 和 nftables 都把规则挂在这些钩子上。iptables 的 filter 表分 INPUT、FORWARD、OUTPUT，和钩子不是同名同义：INPUT 大致在 `LOCAL_IN`，FORWARD 在 `FORWARD`，OUTPUT 在 `LOCAL_OUT`。nat 表的 PREROUTING 做 DNAT，POSTROUTING 做 SNAT / MASQUERADE。

连接跟踪 `nf_conntrack` 在 PRE_ROUTING 和 LOCAL_OUT 给流建项，记住五元组和状态：NEW、ESTABLISHED、RELATED、INVALID。NAT 要改地址就必须有这张表，否则回包对不上。表满时新连接建不了项，表现是偶发连接失败，而旧连接还在。`/proc/sys/net/netfilter/nf_conntrack_max` 是上限，`nf_conntrack_count` 是当前数量。

过滤发生在 `ip_rcv()` 之后、套接字之前。所以 tcpdump 在 `ptype_all` 仍能看到将被 INPUT 丢掉的包。Native XDP 丢掉的包则两边都看不到：没有 skb，也没有 conntrack。

## 调用链

```text
ip_rcv()
  NF_INET_PRE_ROUTING
    nf_conntrack_in()
    DNAT 规则
  路由
  本机: NF_INET_LOCAL_IN -> filter INPUT
  转发: NF_INET_FORWARD
ip_output()
  NF_INET_LOCAL_OUT
  NF_INET_POST_ROUTING  SNAT
    nf_hook_slow() 按优先级调用注册函数
```

`conntrack -L` 或 `cat /proc/net/nf_conntrack` 是这张表的用户态视图。表项里的地址已经是 NAT 之后的样子，读的时候要分 original 和 reply 元组。

## 实验

```bash
sudo iptables -L -n -v
sudo nft list ruleset | head
sysctl net.netfilter.nf_conntrack_max 2>/dev/null || echo "conntrack 模块可能未加载"
# 只在 veth 上加一条统计，不改管理口的策略
sudo iptables -I INPUT -i veth-host -p icmp -j ACCEPT
ping -c 2 10.200.0.2
sudo iptables -L INPUT -n -v | head
sudo iptables -D INPUT -i veth-host -p icmp -j ACCEPT
```

计数增加说明包走到了 `LOCAL_IN`。若在规则之前用 XDP_DROP，这个计数不该增加。这一课先不要加载 XDP。

## 工程拷问

1. 抓包能看到 SYN，应用却 `ECONNREFUSED` 或超时，监听端口是开的。你怎样用钩子位置区分「INPUT 丢了」和「根本没进这张网卡」？
2. NAT 后面的客户端源端口耗尽和 `nf_conntrack` 表满，在症状上都很像「新连接失败、老连接还在」。你读哪个文件把两件事分开？

## 修订
