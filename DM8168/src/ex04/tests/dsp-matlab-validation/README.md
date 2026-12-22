# DM8168 板端输出与 MATLAB 数值对照

两组实验均使用 MATLAB 独立计算 Q15 FIR 双耳卷积参考输出，再逐采样点与 DM8168 C674x DSP 的数字输出比较。

| 实验 | 输入 | 方向 | 对比采样值数（双耳合计） | 最大绝对误差 |
|---|---|---|---:|---:|
| [离线文件验证](matlab_dsp_comparison.txt) | 5 秒线性扫频 | 仰角 40°、方位角 45° | 442,022 | 0 LSB |
| [实时多方向验证](realtime-multidir/README.md) | 实时采集粉红噪声 | 5 个静态方向 | 4,413,440 | 0 LSB |

离线实验包含 511 帧卷积尾部。实时实验按每轮实际输入和输出对齐，比较引擎返回的全部帧。五个方向的左右耳误差和输入电平见[实时验证结果](realtime-multidir/results/comparison.csv)。

以下步骤用于复核离线固定方向模式 `spatial40`。实时采集及重测步骤见[实时实验说明](realtime-multidir/README.md)。

## 离线验证所需文件

| 文件 | 来源 |
|---|---|
| [input.wav](input.wav) | 本次板端实测使用的线性扫频输入 |
| [output.wav](output.wav) | 第一次板端运行的输出。三次输出逐字节相同，保留一份 |
| [L40e045a.wav](../../assets/hrir/mit_kemar/elev40/L40e045a.wav) | 原仓库左耳 512 点 HRIR |
| [R40e045a.wav](../../assets/hrir/mit_kemar/elev40/R40e045a.wav) | 原仓库右耳 512 点 HRIR |
| [verify_dsp_40e045.m](verify_dsp_40e045.m) | 实测使用的 MATLAB 参考计算和逐点误差比较脚本 |

## 在 MATLAB 中复核

1. 将上表中的四个 WAV 和一个脚本复制到新的空文件夹。
2. 运行 `verify_dsp_40e045`。脚本在所选目录写入 `matlab_dsp_comparison.txt`。
3. 核对输入 220500 帧、输出 221011 帧（含 511 帧尾部）。脚本将双声道平均后向零截断，逐耳进行全长卷积，按 Q15 舍入、饱和至 PCM16，再与板端结果比较。超过 1 LSB 的采样值数量为零时显示 PASS。

在完整仓库下，Linux 用户也可以从本目录运行以下命令准备副本。

    dest=$(mktemp -d)
    cp input.wav output.wav verify_dsp_40e045.m "$dest/"
    cp ../../assets/hrir/mit_kemar/elev40/[LR]40e045a.wav "$dest/"
    echo "$dest"

## 测试输入与文件核对

本实验与 DSP 音频块耗时测试使用同一份 [input.wav](input.wav)。复核时直接使用该文件，无需重新生成音频。

输入为 5 秒、44100 Hz、PCM16 双声道信号，左右声道相同。用秒表示时间 t，瞬时频率为 220 + 760t Hz，5 秒终点的理论频率为 4020 Hz。每个采样值按 9500 × sin(2π × (220t + 380t²)) 向零截断。时间从 0 开始，最后一帧位于 5 秒之前。

输入 MD5 为 `6340e81c4519a33cf8dcc31e14224034`，输出 MD5 为 `d55f880872532ce7f77256c762d37f95`。
