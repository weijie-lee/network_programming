# 第一课：eBPF 观察协议栈

## 原理

eBPF 是内核里的一个验证过的虚拟机。用户态把字节码装进内核，Verifier 证明它会结束、不会越界读、不会随便调内核函数，然后 JIT 成本地代码。程序通过 Maps 和用户态交换数据：哈希、数组、环形缓冲最常用。

观察协议栈优先用稳定挂点，而不是随便挑一个会改名的内部函数：

- tracepoint：内核承诺的事件，例如 `netif_receive_skb`、`tcp_retransmit_skb`。
- fentry/fexit：附在函数入口和返回，能读参数和返回值。
- kprobe：按符号下断，内核版本一变就可能断。

`bpftrace` 适合一两行的问题。`bpftool prog show` 能列出已经挂上的程序。观测程序只读 skb 的字段，不改数据路径。这和 XDP 会决定包的命运不同。

Verifier 拒绝无界循环和未检查的指针。所以「在 eBPF 里写一个完整 TCP 栈」不是这条虚拟机的用法。观测、分类、早期丢弃、重定向才是。

## 调用链

```text
用户态 bpf() 系统调用
  加载程序 -> Verifier -> JIT
  附着到 tracepoint / fentry / cgroup / XDP / TC

事件发生
  内核调用 BPF 程序
    lookup/update map
用户态
  bpf_map_lookup 或 ringbuf 读取
```

`struct __sk_buff` 是程序看到的镜像，和内核里的 `struct sk_buff` 不是同一块内存布局。读长度用 `skb->len`，读协议要按提供的 helper，不要把内核头文件里的偏移硬编码进程序。

## 实验

工具装好之后：

```bash
bpftool version
sudo bpftrace -e 'tracepoint:net:netif_receive_skb { @[comm] = count(); }' 
# 另开终端 ping -c 3 10.200.0.2 后 Ctrl-C 结束 bpftrace
```

输出里应有 `ping` 或软中断线程的计数。没有 tracepoint 时，先 `ls /sys/kernel/debug/tracing/events/net`。不要把探测留在生产机上过夜。

## 工程拷问

1. 为什么用 kprobe 钩 `tcp_v4_rcv` 做仪表盘，比用 tracepoint 更脆？
2. Verifier 拒绝了你的循环。改成有界循环和改成在用户态聚合，哪一种仍然算「在数据路径上」？

## 修订
