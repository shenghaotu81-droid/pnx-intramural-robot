"""在电脑端按 START 分段，画出一轮跟随的速度指令、反馈和串口模式。"""

import argparse

from matplotlib.figure import Figure


def read_run(source, run):
    # 按出现顺序编号，同一秒内重启也能分开。默认只保留最后一段。
    number = 0
    start = None
    rows = []
    for line in source:
        if line.startswith("START,"):
            if number == run:
                break
            number += 1
            start = line.strip().split(",")
            rows.clear()
        elif start and line.startswith("DATA,") and (run is None or number == run):
            fields = line.split(",")
            if len(fields) == 9:
                try:
                    rows.append(tuple(map(float, fields[1:])))
                except ValueError:
                    continue  # 跳过中断写入或混入诊断信息的残行。

    if not start or (run is not None and number != run):
        raise SystemExit(f"找不到指定启动段，日志共 {number} 段")
    if not rows:
        raise SystemExit(f"第 {number} 段没有 DATA 记录")
    return number, start, rows


def join_auto_segments(rows):
    # 只累计同一 Auto 段内的帧间隔。下一段首帧沿用上一段末帧的累计时间。
    result = []
    elapsed_us = 0
    previous_us = None
    for row in rows:
        if row[-1] != 1:
            previous_us = None
            continue
        if previous_us is not None:
            elapsed_us += row[0] - previous_us
        elif result:
            # 拼接处插入一行 nan，让指令、反馈和模式曲线同时断开。
            elapsed_us += 500000; result.append((float("nan"),) * len(row))
        result.append((elapsed_us, *row[1:]))
        previous_us = row[0]
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=argparse.FileType("r", encoding="utf-8", errors="replace"),
                        help="日志路径，传 - 从标准输入读取")
    parser.add_argument("--run", type=int, help="启动序号，从 1 开始，默认最后一次")
    parser.add_argument("--auto", action="store_true", help="只画 mode=1 的自动帧，按各段累计时间拼接")
    parser.add_argument("-o", default="follow.png", help="输出图片，默认 follow.png")
    args = parser.parse_args()
    if args.run is not None and args.run < 1:
        parser.error("启动序号从 1 开始")
    number, start, rows = read_run(args.log, args.run)
    if args.auto:
        rows = join_auto_segments(rows)
        if not rows:
            raise SystemExit(f"第 {number} 段没有 Auto 模式的 DATA 记录")

    # 横轴从保留的第一帧起算。反馈中的 nan 由 Matplotlib 断线显示。
    columns = list(zip(*rows))
    seconds = [(t - rows[0][0]) / 1e6 for t in columns[0]]
    fig = Figure(figsize=(12, 7), constrained_layout=True)
    axes = fig.subplots(4, sharex=True, gridspec_kw={"height_ratios": [3, 3, 3, 1]})
    fig.suptitle(f"Run {number}    START {start[1]}\n{'    '.join(start[2:])}")
    for i, label in enumerate(("vx (m/s)", "vy (m/s)", "omega (rad/s)")):
        axes[i].plot(seconds, columns[i + 1], "-", label="cmd", linewidth=0.5)
        axes[i].plot(seconds, columns[i + 4], "-", label="feedback", linewidth=0.5)
        axes[i].set_ylabel(label)
        axes[i].grid(alpha=0.25)
    axes[0].legend(ncol=2)
    axes[3].step(seconds, columns[7], "-", where="post", color="0.3")
    axes[3].set_yticks([0, 1, 2], ["Manual", "Auto", "Fault"])
    axes[3].set_xlabel("Cumulative Auto time (s)" if args.auto else "Time (s)")
    fig.savefig(args.o, dpi=150)


if __name__ == "__main__":
    main()
