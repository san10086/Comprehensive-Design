"""Render report figures from project data and recorded experiment metrics."""
from pathlib import Path
import hashlib
import json
import shutil
import wave

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PIC = HERE / "pic"
PIC.mkdir(exist_ok=True)
plt.rcParams.update({
    "font.family": "sans-serif",
    "font.sans-serif": ["Microsoft YaHei", "SimHei", "DejaVu Sans"],
    "axes.unicode_minus": False,
    "font.size": 10,
    "axes.spines.top": False,
    "axes.spines.right": False,
    "pdf.fonttype": 42,
})
BLUE, TEAL, GOLD = "#214568", "#337D83", "#C18B38"
manifest = {"inputs": {}, "metrics": {}}


def source(relative):
    path = ROOT / relative
    manifest["inputs"][relative] = hashlib.sha256(path.read_bytes()).hexdigest()
    return path


def finish(fig, name):
    fig.savefig(PIC / name, bbox_inches="tight", pad_inches=0.12)
    plt.close(fig)


def main():
    fig, ax = plt.subplots(figsize=(6.5, 2.5), layout="constrained")
    for ear, color in [("L", BLUE), ("R", TEAL)]:
        path = source(f"assets/hrir/original/{ear}40e045a.wav")
        with wave.open(str(path), "rb") as wav:
            rate = wav.getframerate()
            assert wav.getsampwidth() == 2 and wav.getnchannels() == 1
            pcm = np.frombuffer(wav.readframes(wav.getnframes()), dtype="<i2")
        ax.plot(np.arange(len(pcm)) * 1000 / rate, pcm / 32768,
                label=f"{'左' if ear == 'L' else '右'}耳", color=color, lw=1.1)
    ax.set(xlabel="时间 / ms", ylabel="归一化幅度", xlim=(0, 512000 / 44100))
    ax.grid(alpha=0.2)
    ax.legend(frameon=False, loc="upper right")
    finish(fig, "hrir-pair.pdf")

    theta = np.linspace(0, 2 * np.pi, 361)
    fig = plt.figure(figsize=(6.5, 3.1), layout="constrained")
    ax = fig.add_subplot(121)
    for offset, label, color in [(0, "圆周 R=3", BLUE), (1, "偏心 E=1", TEAL)]:
        ax.plot(3 * np.sin(theta), 3 * np.cos(theta) - offset,
                label=label, color=color)
    ax.scatter([0], [0], c="black", s=18, label="听者")
    ax.set(xlabel="右 x", ylabel="前 y", aspect="equal", title="水平轨迹")
    ax.grid(alpha=0.2)
    ax.legend(frameon=False, fontsize=8, loc="upper right")
    ax = fig.add_subplot(122, projection="3d")
    angle = np.deg2rad(40)
    ax.plot(2 * np.sin(theta), 2 * np.cos(angle) * np.cos(theta),
            2 * np.sin(angle) * np.cos(theta), color=BLUE, label="40°斜圈")
    ax.plot(2 * np.sin(theta), np.full_like(theta, 3),
            2 * np.cos(theta), color=GOLD, label="面前竖圈")
    ax.scatter([0], [0], [0], c="black", s=18)
    ax.set(xlabel="右 x", ylabel="前 y", zlabel="上 z", title="固定三维轨迹")
    ax.set_box_aspect((1, 1.25, 1))
    ax.view_init(elev=23, azim=-55)
    ax.tick_params(labelsize=8)
    ax.legend(frameon=False, fontsize=8, loc="upper left")
    finish(fig, "motion-trajectories.pdf")

    p = source("docs/evidence/rpe-pcm-flow-2026-12-01/stable01-analysis.json")
    data = json.loads(p.read_text(encoding="utf-8"))
    final = data["final"]
    values = [data["rpe_average_us_per_block"] / 1000,
              final["process_max_us"] / 1000,
              final["service_max_us"] / 1000,
              final["input_to_write_max_us"] / 1000, 1024000 / 44100]
    manifest["metrics"]["board_timing_ms"] = values
    fig, ax = plt.subplots(figsize=(6.5, 2.8), layout="constrained")
    labels = ["平均 RPE 处理", "最长 RPE 处理", "最长块服务", "捕获返回至写入接受", "1024 帧块时长"]
    bars = ax.barh(labels, values, color=[BLUE, BLUE, TEAL, TEAL, GOLD], height=0.56)
    ax.bar_label(bars, labels=[f"{v:.3f}" for v in values], padding=4, fontsize=9)
    ax.invert_yaxis()
    ax.set(xlabel="时间 / ms", xlim=(0, 27))
    ax.grid(axis="x", alpha=0.18)
    ax.set_axisbelow(True)
    finish(fig, "board-timing.pdf")

    ui = source("docs/evidence/task3-hdmi-2026-12-03/ui-sync8-local/1920-real-wav-replay-sweep.png")
    shutil.copy2(ui, PIC / "ui-waveform.png")
    manifest["geometry"] = {
        "coordinates": "right x, front y, up z; relative units",
        "horizontal": "x=3 sin(theta), y=3 cos(theta)-E; E=0 or 1",
        "tilted": "x=2 sin(theta), y=2 cos(40deg) cos(theta), z=2 sin(40deg) cos(theta)",
        "front_circle": "x=2 sin(theta), y=3, z=2 cos(theta)",
    }
    output = HERE / "build" / "figure-data-manifest.json"
    output.parent.mkdir(exist_ok=True)
    output.write_text(json.dumps(manifest, indent=2, ensure_ascii=False), encoding="utf-8")
    print("Generated 3 vector figures, 1 sourced screenshot and a data manifest")


if __name__ == "__main__":
    main()
