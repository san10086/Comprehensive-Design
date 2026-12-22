# DM8168 DSP 音频块耗时测试

本实验在 DM8168 的 C674x DSP 上测量 Q15 FIR 双耳卷积的逐块耗时。两组测试均采用 44,100 Hz 双声道 PCM16，每耳 512 个抽头，每个完整块 1,024 帧，对应 **23.220 ms** 的处理时间预算。

| 测试方式 | 方向与轮数 | 完整块数 | 平均耗时 (ms) | P95 (ms) | 最大耗时 (ms) | 超时块数 |
|---|---|---:|---:|---:|---:|---:|
| [离线文件输入](results/) | 固定方向，3 轮 | 645 | 0.921752 | 0.922 | 0.960 | 0 |
| [实时采集与播放](realtime-multidir/README.md) | 5 个方向，各 3 轮 | 38,760 | 0.921770 | 0.924 | 0.960 | 0 |

两组测试中，DSP 平均处理一个完整块约需 **0.922 ms**，占单块预算的 **3.97%**。表中只统计 DSP 处理时间，端到端延迟还涉及音频采集、通信、排队与播放。

本文第 2～5 节介绍离线实验和板端复测步骤。第 6 节给出同一方向下的两种输入模式对比。实时实验的方向设置、逐轮记录和板端命令见[实时采集下的多方向测试](realtime-multidir/README.md)。

## 1. 目录与文件

- **[realtime-multidir/](realtime-multidir/README.md)** 包含实时多方向实验的计时源码、脚本和测试结果。
- **[src/](src/)** 包含离线实验的计时源码。
  - [block_time.h](src/block_time.h) 计算时间戳差值并换算耗时。
  - [sphdec1_copy.c](src/sphdec1_copy.c) 在 DSP 端采集时间戳并返回耗时。
  - [rpeDsp.c](src/rpeDsp.c) 在 ARM 端接收、解析并记录耗时。
- **[results/](results/)** 保存三次离线板端测试的逐块记录。
  - [run1.csv](results/run1.csv) 第一次测试
  - [run2.csv](results/run2.csv) 第二次测试
  - [run3.csv](results/run3.csv) 第三次测试
- **[README.md](README.md)** 说明测试条件、计时方法和结果复核步骤。
- **[timing.awk](timing.awk)** 从计时日志提取逐块数据，检查帧数并计算统计指标。
- **[dsp-block-timing-board.tar.gz](./dsp-block-timing-board.tar.gz)**  仅用于离线复测，包含预编译程序与配套固件。

## 2. 离线文件输入的测试条件

| 项目 | 配置 |
|---|---|
| 处理平台 | DM8168，ARM 与 C674x DSP 通过 RPE 通信 |
| 算法 | 单声源 Q15 FIR 双耳卷积，每耳 512 个抽头 |
| 固定方向 | `spatial40`，仰角 40°、方位角 45° |
| 输入信号 | 5 秒线性扫频，220 Hz 至 4020 Hz，左右声道相同 |
| 音频格式 | 44100 Hz，双声道 PCM16，共 220500 帧 |
| 处理方式 | 离线文件处理，完整块为 1024 帧，重复运行三次 |

三次测试使用同一份 `input.wav`，文件 MD5 为 `6340e81c4519a33cf8dcc31e14224034`。仓库中的 CSV 作为历史基准。复核时需在开发板上重新采集耗时，具体步骤见第 5 节。

## 3. 计时方法与源码改动

本测试在小组原有的空间音频处理流程中增加计时功能。下表中的工程路径均相对于 `DM8168/src/ex04/`。

| 本目录文件 | 原工程路径 | 本次改动 |
|---|---|---|
| `src/block_time.h` | `无（新增文件）` | 新增。根据时间戳差值和计数器频率计算耗时。 |
| `src/sphdec1_copy.c` | `dsp/rpe/sphdec1_copy.c` | 基于原文件修改。在调用 `rpe_spatial_process()` 前后读取时间戳，使用 `dataSize` 返回固定方向模式下的耗时编码。 |
| `src/rpeDsp.c` | `host/rpe/rpeDsp.c` | 基于原文件修改。检查计时固件标记，解析耗时编码，并将帧数与耗时写入日志。 |

DSP 通过 `Timestamp_getFreq()` 获取计数器频率，通过两次 `Timestamp_get32()` 读取开始和结束时的计数值。计数差除以频率得到秒数，按最接近的 **2 μs** 编码。ARM 端将编码乘以 2，得到以微秒计的耗时。例如，`DSP_TIME,1024,940` 表示处理 1024 帧耗时 940 μs，即 0.940 ms。

计时范围包括函数内的 PCM 复制、空间音频处理及调用期间发生的中断。ARM 文件读写、RPE 通信往返和播放等待均在计时区间之外。统计时未单独扣除读取时间戳的开销。

> 为便于查阅，三个文件集中保存在 `src/`，源码保留了原工程的头文件引用。使用随附的运行包复测无需重新编译。若要修改源码并重新构建 ARM 程序和 DSP 固件，需要完整的 ex04 计时工程和 TI 工具链。此目录不能单独编译成板端程序，请勿直接覆盖主工程的同名文件。

## 4. 统计方法与实测结果

每次运行产生 217 条记录。统计包含首块在内的 215 个完整块（`full`）。最后一个 340 帧的短块（`partial`）和 511 帧的卷积尾块（`tail`）均保留在 CSV 中，单独列出，不参与完整块统计。

完整块的时间预算为 1024 ÷ 44100 × 1000 ≈ 23.220 ms。实际耗时超过对应帧数的时间预算时，`over_budget` 记为 1。P95 采用最近秩法，将耗时从小到大排列，每次取第 205 项，合并后取第 613 项。

| 测试 | 完整块数 | 平均耗时 (ms) | 最小耗时 (ms) | P95 (ms) | 最大耗时 (ms) | 超时块数 |
|---|---:|---:|---:|---:|---:|---:|
| 第 1 次 | 215 | 0.9218 | 0.920 | 0.922 | 0.940 | 0 |
| 第 2 次 | 215 | 0.9217 | 0.920 | 0.922 | 0.942 | 0 |
| 第 3 次 | 215 | 0.9218 | 0.920 | 0.922 | 0.960 | 0 |
| **三次合并** | **645** | **0.9218** | **0.920** | **0.922** | **0.960** | **0** |

合并结果由 645 条完整块记录直接计算。平均耗时占单块预算的 **3.97%**，最长耗时出现在第 3 次第 106 块。该结果表明，在本次固定方向、离线处理条件下，DSP 计算时间有充足余量。整机端到端延迟和实时播放稳定性仍需结合采集、通信、排队和播放环节评估。

## 5. 在 DM8168 开发板上复测离线实验

复核需要在开发板上加载计时固件并处理随包的 WAV 文件。每次运行都会产生新的逐块耗时记录。该测试使用文件输入，不涉及实时采集。

### 5.1 准备运行环境

使用已配置 SysLink、RPE 和 `/usr/bin/firmware_loader` 的 DM8168 EVM。原测试使用 TI EZSDK 5.05.01.04 和 Linux 2.6.37。请先确认没有其他应用占用 DSP，运行脚本会启动并在结束时停止计时固件。

板端运行包 [dsp-block-timing-board.tar.gz](./dsp-block-timing-board.tar.gz) 与本 README 位于同一目录。包内含配套的 ARM 程序、DSP 固件、HRIR、输入音频及板端脚本。保留完整目录，避免校验失败。

若开发板已有同版本运行目录且包含 `board_compat.sh`，直接进入 5.2。首次部署时，在 Ubuntu 终端进入包含本 README 和运行包的目录（仓库内路径为 `DM8168/src/ex04/tests/dsp-block-timing/`），再执行下方命令。以下命令适用于开发板已挂载该 EZSDK NFS 根文件系统的情况，请按实际挂载路径设置 `ROOTFS`。若目标目录已存在，命令会停止，避免覆盖历史记录。

```sh
ROOTFS="$HOME/ti-ezsdk_dm816x-evm_5_05_01_04/filesystem/ezsdk-dm816x-evm-rootfs"
(
    set -e
    echo "9d195b1027bd6bf9d1858d8b3286eef0d704836012343fe184bb130757a62a17  dsp-block-timing-board.tar.gz" | sha256sum -c -
    sudo mkdir "$ROOTFS/home/root/dsp-block-timing"
    sudo tar --no-same-owner -xzf dsp-block-timing-board.tar.gz -C "$ROOTFS/home/root"
)
```

### 5.2 在开发板串口终端运行

以 root 登录开发板 Linux，在 Tera Term 中执行以下命令。若使用其他安装路径，请调整第一行。

```sh
(
cd /home/root/dsp-block-timing || exit 1
unset EX04_APP EX04_DSP_IMAGE EX04_HRIR_ROOT
export EX04_FIRMWARE_LOADER=/usr/bin/firmware_loader
for i in 1 2 3; do
    echo "Run $i"
    sh board_compat.sh || break
done
)
```

每次记录终端打印的 `Results:` 路径，确认运行结束时出现 `TIMING_OK`。脚本先核对文件，再通过 `run-rpe.sh` 启动 DSP 并处理音频，最后使用 `timing.awk` 统计新日志。若失败，检查该次目录中的 `check.log` 或 `run.log`。若提示 DSP 停止失败，先确认固件状态再重试。

### 5.3 记录与判读

- 分别保留三次新生成的 `results-*` 目录。用 `command.txt`、`environment.txt` 和 `files.txt` 核对运行条件，保留 `run.log`、`blocks.csv`、`summary.txt` 和 `output.wav`。不要覆盖仓库中的三份历史 CSV。
- 每次应有 215 个完整块、1 个短块和 1 个尾块。`TIMING_OK` 表示处理和计时记录检查完成。是否超时需另看 `over_budget`，原实验每次均为 `0/215`。
- 将新测的均值、P95、最大值和超时块数与第 4 节逐次比较，记录差异。计时值允许有波动，原实验最大值 0.960 ms 仅供对照。每个完整块的时间预算约为 23.220 ms。

## 6. 实时采集与离线输入对比

实时测试通过 P2 采集电脑播放的粉红噪声，经 DSP 处理后由 P4 输出。每轮固定一个方向，采集约 60 秒，共 2,584 个完整块。五个方向的结果见[分方向统计表](realtime-multidir/results/performance_summary.csv)。

为控制方向差异，下表只比较两组实验共有的 **仰角 40°、方位角 45°**。实时数据取自第 4、7、15 轮。两组均保留首块，仅统计完整块。

| 输入模式 | 完整块数 | 平均耗时 (ms) | P95 (ms) | 最大耗时 (ms) | 超时块数 |
|---|---:|---:|---:|---:|---:|
| 离线扫频文件 | 645 | 0.921752 | 0.922 | 0.960 | 0 |
| 实时采集粉红噪声 | 7,752 | 0.921673 | 0.924 | 0.942 | 0 |

两组平均耗时相差约 0.08 μs，小于单块计时步长 2 μs。由于音源和测试时长不同，这组数据只能说明两种条件下测得的平均耗时接近，无法据此判断哪种输入模式更快。

此前一次测试在第 6 轮出现一次播放缓冲区欠载，该批次未纳入汇总。表中实时数据来自随后通过检查的完整 15 轮，详见[逐轮记录](realtime-multidir/results/runs.csv)和[异常处理说明](realtime-multidir/README.md#实验异常及处理说明)。

### 复核统计结果

在本目录（`dsp-block-timing/`）下使用 Python 3.5 或更新版本执行以下命令。

```sh
python3 realtime-multidir/report.py
```

脚本读取本目录下的三份离线 CSV 和实时实验的逐块记录、逐轮汇总及引擎状态，重新生成[分方向统计表](realtime-multidir/results/performance_summary.csv)和[同方向输入模式对比表](realtime-multidir/results/input_modes.csv)。成功后显示 `REPORT_OK 15 runs / 38760 blocks`。

该命令只复核已保存的数据。若要重新采集实时数据，请使用配套的 `dsp-realtime-multidir-timing` 板端程序和固件，按[实时实验复测步骤](realtime-multidir/README.md#复核与板端重测)操作。
