# DM8168 板端 Q15 FIR 与 FFT 卷积对比

在 DM8168 C674x DSP 上处理同一份 WAV，比较 Q15 时域 FIR 与单精度 FFT 重叠相加法（OLA）。本目录只用于性能比较实验，不改变正式工程的算法选择。

## 实测结果

| 算法 | 完整块 | 平均耗时 (ms) | 最小 (ms) | P95 (ms) | 最大 (ms) | 超时块 | 最大误差 (LSB) |
|---|---:|---:|---:|---:|---:|---:|---:|
| Q15 FIR | 645 | 0.923833 | 0.920 | 0.924 | 0.950 | 0 | 0 |
| FFT OLA | 645 | 1.036471 | 1.034 | 1.038 | 1.074 | 0 | 1 |

FFT 平均每块多用 0.112638 ms，较 FIR 增加 12.19%。在本次分块大小、滤波器长度和实现条件下，优先采用 Q15 FIR。结论仅适用于本组实现，不能推广到所有 FFT 库或滤波器长度。

## 条件与统计方法

- 方向为仰角 40°、方位角 45°（40e045），左右耳 HRIR 各 512 抽头。输入为 44.1 kHz 双声道 PCM16 文件，每块 1024 帧，时间预算为 23.219955 ms。
- FFT 使用 2048 点基 2 变换，预先计算滤波器频谱，左右耳滤波器分别放在复数的实部和虚部。每块执行正变换、频域相乘、逆变换、重叠相加及 PCM 转换。
- 顺序为 FIR1、FFT1、FFT2、FIR2、FIR3、FFT3。每轮统计 215 个完整块，排除 340 帧末块和 511 帧卷积尾部。合并 P95 由每种算法的 645 个完整块计算。
- 计时覆盖 DSP 端音频块处理，分辨率为 2 微秒。未计入 ARM 文件读写、跨核往返及声卡延迟。零超时仅反映本次离线测试中的 DSP 处理时间。
- 每轮以先前归档的板端 Q15 输出为参考，逐样本核对全部 221011 帧双声道音频，包含卷积尾部。FIR 要求完全相同，FFT 容差为 1 LSB。六轮均通过。
- 批次 `ab-20121010-113852-1185` 的六份逐块计时记录按算法和轮次命名，保存在 [results/raw/](results/raw/) 中。[板端复核记录](results/board_results.csv) 来自 Ubuntu 上 compare.py 的终端输出。[完整统计表](results/performance_summary.csv) 的耗时指标由原始数据计算，archived_peak_lsb 来自先前的音频验证，合并行取三次最大值。原始输出音频和完整日志另存。

![两种实现的平均耗时、最大耗时、标准差和变异系数](results/performance.png)

## 逐块稳定性

| 指标 | Q15 FIR | FFT OLA |
|---|---:|---:|
| 完整块耗时极差（μs） | 30 | 40 |
| 完整块总体标准差（μs） | 1.805210 | 2.882914 |
| 完整块变异系数 | 0.195405% | 0.278147% |
| 平均耗时占时间预算 | 3.9786% | 4.4637% |
| 平均时间余量（ms） | 22.296122 | 22.183483 |

每种算法合并三轮的 645 个完整块。极差为最大值减最小值，总体标准差用分母 645，变异系数为标准差除以平均值后乘 100%。P95 取从小到大第 613 个值。

![六轮逐块耗时折线图](results/block-times.png)

每轮最大值都在首块。正式统计保留首块。作为补充检查，分别去掉三轮首块后，每种算法剩 642 块，FIR 和 FFT 平均耗时分别为 0.923723 和 1.036299 ms，排序不变。仅凭这些记录不能确定首块偏慢的原因。当前批次中 FIR 的逐块波动更小。

## 复核已有记录

按下列结构保存结果。两个脚本与本说明文件放在同一目录，与 `results/` 同级。

```text
results/
├── raw/
│   ├── fir1.csv
│   ├── fir2.csv
│   ├── fir3.csv
│   ├── fft1.csv
│   ├── fft2.csv
│   └── fft3.csv
├── board_results.csv
├── performance_summary.csv
├── performance.png
└── block-times.png
```

在本目录中依次执行以下命令，无需启动开发板。

```bash
python3 stability.py
python3 -B plot_results.py
```

1. 统计脚本使用 Python 3.5 或更高版本的标准库，读取 `results/raw/` 下的六份 CSV，检查每轮 217 条记录的块号、类型、帧数、计时单位及超时标记。与 `results/board_results.csv` 核对通过后，生成或覆盖 `results/performance_summary.csv`，终端显示 `TIMING_STATS_OK`。
2. 绘图脚本调用统计脚本中的读取函数，使用同一批原始记录生成或覆盖 `results/performance.png` 和 `results/block-times.png`。

这套目录用于归档已完成的实验。开发板新生成的批次仍保留原始轮次目录及其中的 `blocks.csv`，供 `compare.py` 核对日志和音频。归档时复制各轮的 CSV 到 `results/raw/` 并按轮次命名，同时更新对应批次的板端复核记录。

## 单声源算法工作区

按源码字段计算，int16_t 和 uint16_t 各 2 字节，float 为 4 字节，复数为两个 float。下表经本机 GCC 的 sizeof 校对。

| 数据结构 | 字段构成 | 字节数 |
|---|---|---:|
| DspSpatialFir | 1536 个输入及历史样本、两耳各 512 个系数 | 5120 |
| FftOla | 2048 个复数工作样本、2048 个复数滤波系数、1024 个复数旋转因子、511 个复数重叠样本、2048 个反转索引 | 49144 |

FFT 单声源工作区约为 FIR 的 9.60 倍。两端共用的配置、输入输出缓冲、代码和栈均未计入。实际固件在 RpeSpatial 内保留含双声源的 DspSpatialState，FFT 与运动滤波器组共用联合体。切换算法不会按表中差值动态分配或释放内存，整机峰值内存需单独测量。

## 每个完整块的理论运算量

设 B = 1024 帧，M = 512 抽头，N = 2048 点，满足 N ≥ B + M − 1。只比较稳态卷积主体，略去初始化、格式转换、归一化、搬运和重叠相加。

- 直接 FIR 的复杂度为 O(BM)。单声源双耳每块进行 2 × 1024 × 512 = 1048576 次定点乘积累加。TI 分支使用 _mpy2ll 并行处理成对的 16 位乘法。
- FFT OLA 的复杂度为 O(N log N)。左右耳滤波器分别放在实部和虚部，共用一次逆变换。正、逆变换合计 2 × 1024 × 11 = 22528 个蝶形，再加 2048 个频点复乘。按源码每个蝶形含一次复乘，合计 24576 次复乘，对应 98304 次实数浮点乘法，未扣除特殊旋转因子的简化。

两类乘法的位宽、并行方式和访存开销不同，运算次数不能直接换算为执行时间。实测显示当前 FIR 更快。

## 代码与复核

- `src/fft_ola.c` 和 `src/fft_ola.h` 实现 FFT 卷积。Q15 FIR 复用主工程的 `../../dsp/dsp_spatial.c`。
- `src/RpeSpatial.c`、`src/RpeSpatial.h` 和 `src/sphdec1_copy.c` 对应实验工程的 dsp/rpe，负责算法分派及 DSP 计时。`src/rpeDsp.c` 对应 host/rpe，负责校验实验固件并读取耗时。两端使用配套标记 0x4654。
- 复用同级 dsp-matlab-validation 的 input.wav 和 output.wav、dsp-block-timing/src/block_time.h 及 ex04/assets 下的 HRIR。无需重复存放音频。

### PC 数值自测

在完整仓库的本目录下使用 Linux、GCC 和 Python 3 运行。脚本在临时目录组装代码，结束后自动清理。该步骤检查数值，不测量 DSP 性能。

```bash
bash test.sh
```

看到 `PC_NUMERIC_OK` 表示通过。可用 PYTHON 环境变量指定解释器。

### 在开发板上重新测量

需要已部署的配套 ARM 程序、含 fft_ola.c 的 DSP 固件以及运行资源。本目录不含完整 SDK 构建环境和固件，普通单算法计时包不适用。在开发板 Linux 运行以下命令。

```sh
cd /home/root/dsp-fir-vs-fft
sh board_compare.sh
```

出现 `CAPTURE_OK` 后记录批次目录。board_compare.sh 通过 timing.awk 统计各轮耗时。在 Ubuntu 的仓库本目录运行以下命令，将参数替换为 NFS 根文件系统中该批次的绝对路径。

```bash
bash test.sh /path/to/ab-YYYYMMDD-HHMMSS-PID
```

脚本调用 compare.py 核对运行顺序、输入与 HRIR 哈希、逐块计时和输出音频。成功后显示 `NUMERIC_OK`，并在当前目录保存该批次的完整 comparison CSV。

