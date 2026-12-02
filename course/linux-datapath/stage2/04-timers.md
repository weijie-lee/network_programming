# 第四课：重传、坚持、Keepalive 与 TIME_WAIT 定时器

## 原理

TCP 靠四个定时器把「等不到下一帧」变成动作。

重传定时器盯着已发送未确认的数据。RTO 从平滑 RTT 估出来，Linux 上最小约 200 毫秒（`TCP_RTO_MIN`），超时后指数退避，重传同一序号。这和快速重传不同：快速重传由重复 ACK 触发，不一定等定时器，放在阶段三。

坚持定时器处理零窗口。对端把窗口收成 0 之后，本端不能再发数据，但必须周期性发 1 字节窗口探测，否则对端窗口恢复时的 ACK 若丢失，两边会永远停着。探测间隔也退避。

Keepalive 默认关闭语义是「应用没开 `SO_KEEPALIVE` 就不探活」。打开后，空闲 `tcp_keepalive_time`（常为 7200 秒）才发第一个探测，之后每 `tcp_keepalive_intvl` 一次，连续 `tcp_keepalive_probes` 次无响应才重置连接。它不产生应用数据，线上是序号为 `snd_una - 1` 的 ACK 探测。NAT 或防火墙的空闲超时往往更短，所以生产里会把这组数改到分钟级。

TIME_WAIT 定时器就是上一课的 60 秒。它不重传数据，到期删除 `inet_timewait_sock`。

`setsockopt(TCP_USER_TIMEOUT)` 给「发出去的数据多久还没被确认就放弃」一个上限，和 Keepalive 的空闲探测不是同一个时钟。

## 调用链

```text
icsk_retransmit_timer -> tcp_retransmit_timer()
icsk 的 probe / tcp_probe_timer()          零窗口坚持
tcp_keepalive_timer()                      仅 SO_KEEPALIVE
inet_twsk 定时器                           TIME_WAIT 到期删除
```

这些定时器都挂在套接字的 `inet_connection_sock` 上，由定时器轮转，不占硬中断。`ss -tin` 能看到 rto、rtt、timer 名字（`on` 重传、`keepalive`、`persist`）。

## 实验

```bash
python3 - << 'PY'
import socket
s = socket.socket()
s.setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)
s.setsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPIDLE, 10)
s.setsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPINTVL, 3)
s.setsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPCNT, 3)
s.bind(("127.0.0.1", 19083)); s.listen(1)
c = socket.socket(); c.connect(("127.0.0.1", 19083))
print("idle, watch ss -tin")
import time; time.sleep(20)
PY
ss -tin sport = :19083
```

空闲超过 10 秒后，`ss -tin` 应出现 keepalive 计时。若在这 20 秒内抓 `lo`，可能看到不含数据的 ACK。把 `tcp_keepalive_time` 的全局值和套接字值对上：套接字选项覆盖全局 sysctl。

## 工程拷问

1. 对端窗口为 0 已经 30 秒，业务线程堵在 `send()`。你该看到 persist 定时器还是重传定时器？为什么继续重传同一大段数据是错的？
2. 连接在中间防火墙后约 5 分钟无数据就被拆掉，应用希望更早发现。你改 Keepalive 还是改 `TCP_USER_TIMEOUT`？两者分别在「完全空闲」和「数据已发出但没有 ACK」时谁会响？

## 修订
