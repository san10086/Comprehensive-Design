# 实时采集下的五方向 DSP 与 MATLAB 数值对照

DM8168 开发板分五次采集音频，每次固定一个方向。MATLAB 使用每轮实际送入 DSP 的输入和该方向的左右耳 HRIR 独立计算参考输出。五轮合计比较 **4,413,440 个采样值**，左右耳最大绝对误差均为 **0 LSB**。

[返回离线与实时验证总览](../README.md) · [查看 MATLAB 原始结果](results/comparison.csv)

## 实测结果

| 仰角 | 方位角 | 方向编码 | 输入 RMS（LSB） | 左耳最大误差（LSB） | 右耳最大误差（LSB） | 超过 1 LSB 的采样值数 | 结果 |
|---:|---:|---:|---:|---:|---:|---:|---|
| 0° | 0° | 32400 | 1674.778 | 0 | 0 | 0 | PASS |
| 0° | 90° | 32490 | 1675.603 | 0 | 0 | 0 | PASS |
| 0° | 180° | 32580 | 1672.796 | 0 | 0 | 0 | PASS |
| 40° | 45° | 46845 | 1663.736 | 0 | 0 | 0 | PASS |
| 60° | 250° | 54250 | 1680.078 | 0 | 0 | 0 | PASS |

每轮 431 个完整块，每块 1,024 帧，共 441,344 帧，约 10.008 秒。每帧有左右两个采样值，因此每轮比较 882,688 个采样值。输入 RMS 按双声道平均并向零截断后的单声道信号计算。各轮输入波形独立，五个方向的平均绝对误差均为 0 LSB。

## 采集与计算方法

电脑连续播放粉红噪声，开发板通过 P2 采集并由 P4 播放，音频格式为 44,100 Hz、双声道 PCM16。ARM 通过 RPE 调用 C674x DSP 的单声源 Q15 FIR 算法（模式 10），左右耳各使用 512 个抽头。

1. ARM 保存声道映射后的 DSP 输入和 DSP 返回的数字输出。输出取自 ARM 淡入处理之前。每轮结束后再写出波形。
2. MATLAB 从零初始状态开始，对每轮输入逐帧求双声道平均并向零截断。分别与左右耳 HRIR 连续卷积，在块边界保留历史。累加结果除以 32768，按半值远离零的规则舍入，再饱和至 PCM16。
3. 实时引擎结束时没有追加 511 帧卷积尾部，因此按原始帧序比较前 441,344 帧。任一采样值绝对误差超过 1 LSB 即判该方向失败。

结果适用于本批次五个静态方向的数字输出。听感、模拟播放链路和端到端延迟不在本次验证范围内。

## 用 MATLAB 复核

本次正式批次为 `validation-full-20121010-131153-1356`。原始音频保存在实验归档中。仅下载本目录可查看结果和代码，逐点复算还需要配套波形。

1. 从实验归档获取 `validation-full-20121010-131153-1356-matlab.zip`，解压到独立空目录。包内共 22 个文件，含 [verify_live.m](verify_live.m)、[directions.txt](directions.txt)、五组输入输出 WAV 和十个 HRIR WAV。使用 MATLAB Online 时将这 22 个文件上传到同一个目录。
2. 运行 `verify_live`，检查五行结果和 `NUMERIC_OK directions=5`。脚本在运行目录生成或覆盖 `comparison.csv`。将其与[归档结果](results/comparison.csv)逐行比较。
3. 文件名中的 `el` 表示仰角，`az` 表示方位角。例如 `el40_az045_input.wav` 和 `el40_az045_output.wav` 对应 `L40e045a.wav`、`R40e045a.wav`。系数库见 [MIT KEMAR](../../../assets/hrir/mit_kemar/)。

## 板端重测

[src/audioEngine.c](src/audioEngine.c) 对应实验工程的 `host/engine/audioEngine.c`，包含成对保存波形的实现。此文件依赖完整的 `dsp-matlab-realtime` 工程。本目录未附预编译的 ARM 程序和 DSP 固件。

已部署配套工程时，先连续播放粉红噪声，在开发板执行以下命令。

```sh
cd /home/root/dsp-matlab-realtime
sh realtime.sh full
```

[realtime.sh](realtime.sh) 依次采集五个方向。确认五次 `TRACE_OK frames=441344` 和最终的 `CAPTURE_OK`。在 Ubuntu 进入本目录，将下方批次名换成新生成的目录名，使用 [export.py](export.py) 导出。默认路径适用于本实验的 EZSDK NFS 根文件系统。

```sh
ROOTFS="$HOME/ti-ezsdk_dm816x-evm_5_05_01_04/filesystem/ezsdk-dm816x-evm-rootfs"
BATCH=validation-full-20121010-131153-1356
python3 export.py "$ROOTFS/home/root/dsp-matlab-realtime/$BATCH"
```

需要 Python 3.5 或更高版本及批次目录读取权限。看到 `EXPORT_OK` 后，使用新生成的 ZIP 按上述步骤运行 MATLAB。新采集的输入 RMS 可能不同，按本轮输入与输出判断误差。
