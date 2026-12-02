#!/usr/bin/env python3
"""Pack lesson markdown into the network_stack subpage."""

import json
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "web" / "network_stack" / "data" / "course.json"

STAGES = [
    ("prep", "环境", "工具链、双网卡和不会弄断 SSH 的实验边界。", ["00-environment.md"]),
    ("stage1", "阶段一", "从 DMA 环、NAPI、skb 到 ARP、IPv4 和 qdisc。", None),
    ("stage2", "阶段二", "握手、挥手、两个队列和四个定时器。", None),
    ("stage3", "阶段三", "窗口、拥塞、小包延迟、epoll 和零拷贝。", None),
    ("stage4", "阶段四", "Netfilter、虚拟网络，以及按层次读丢包计数器。", None),
    ("stage5", "阶段五", "eBPF 观测、XDP、DPDK 和用户态协议栈的边界。", None),
]


def title_of(text: str, fallback: str) -> str:
    for line in text.splitlines():
        if line.startswith("# "):
            return line[2:].strip()
    return fallback


def lessons_from(folder: pathlib.Path):
    items = []
    for path in sorted(folder.glob("*.md")):
        body = path.read_text(encoding="utf-8")
        items.append({
            "slug": path.stem,
            "title": title_of(body, path.stem),
            "body": body,
        })
    return items


def main():
    stages = []
    for stage_id, label, blurb, names in STAGES:
        if names is None:
            items = lessons_from(ROOT / stage_id)
        else:
            items = []
            for name in names:
                path = ROOT / name
                body = path.read_text(encoding="utf-8")
                items.append({
                    "slug": path.stem,
                    "title": title_of(body, path.stem),
                    "body": body,
                })
        stages.append({
            "id": stage_id,
            "title": label,
            "blurb": blurb,
            "lessons": items,
        })
    payload = {
        "intro": "这是协议栈课程的子页面。从环境准备读起，每一课都包含原理、内核调用链、实验和拷问。标记已读只存在这台浏览器里。",
        "stages": stages,
    }
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")
    count = sum(len(stage["lessons"]) for stage in stages)
    print(f"wrote {OUT} lessons={count} bytes={OUT.stat().st_size}")


if __name__ == "__main__":
    main()
