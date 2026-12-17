# DM8168 板端输出与 MATLAB 数值对照

验证固定方向 spatial40（仰角 40°、方位角 45°）下，板端 Q15 FIR 双耳卷积输出是否与 MATLAB 独立计算结果一致。左右耳共 442022 个采样值，主体及卷积尾部最大绝对误差均为 **0 LSB**。详见[实测报告](matlab_dsp_comparison.txt)。

**后续测试计划**

- **多方向测试**　将选取多个具有不同仰角和方位角的方向，使用同一段扫频信号，分别采集各方向的 DSP 板端输出，并使用对应的左右耳 HRIR 在 MATLAB 中计算参考结果。每个方向将分别记录最大绝对误差、平均绝对误差和误差超过 1 LSB 的采样值数量。
- **实时采集模式**　后续将在实时采集过程中记录送入 DSP 的音频块及对应的数字输出。MATLAB 将使用同一段输入和对应方向的 HRIR 计算参考结果，按帧对齐后逐采样点比较，统计最大绝对误差、平均绝对误差和误差超过 1 LSB 的采样值数量。

## 验证所需文件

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
