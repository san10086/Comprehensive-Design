# DM8168 房间模块数值验证

在 44.1 kHz、双声道 PCM16 条件下，将 PC 模拟运行和 DM8168 板端文件处理的输出分别与 Python 双精度模型量化后的参考音频逐样本比较。8 组均通过，最大绝对误差为 1 LSB。两端对应输出文件的 SHA-256 全部一致。

| 用例 | 房间与声源距离 | 输出帧数 | PC / DSP 最大误差（LSB） |
|---|---|---:|---:|
| dry-near | 干声，1 m | 828 | 0 / 0 |
| small-near | 小房间，1 m | 20797 | 0 / 0 |
| small-mid | 小房间，4 m | 18749 | 0 / 0 |
| small-far | 小房间，8 m | 17725 | 0 / 0 |
| hall-near | 大厅，1 m | 48445 | 1 / 1 |
| dual-small | 小房间，1 m、8 m | 20797 | 0 / 0 |
| dual-hall | 大厅，1 m、8 m | 48445 | 0 / 0 |
| dual-swapped | 大厅，8 m、1 m | 42301 | 0 / 0 |

## 输入与判据

输入为 317 帧确定性测试信号。单声源取左右平均，仰角、方位角均为 0°。双声源分别取左右声道，仰角均为 0°，方位角为 270° 和 90°。参考模型见 [room_reference.py](../room_reference.py)，用例和判据见 [room_acceptance.py](../../../tools/rpe/room_acceptance.py)。清单中距离单位为 0.1 m。

最大绝对误差须不超过 4 LSB。干声尾部应有 511 帧。混响输出须至少保留 8820 帧尾音、末 8820 帧幅度不超过 1 LSB，未输出的参考尾段也须不超过 1 LSB。

[PC 误差表](results/pc_errors.csv) · [板端误差表](results/board_errors.csv) · [用例参数](fixtures/room-cases.json)

## 复核

在完整仓库的 `DM8168/src/ex04/tests/rpe/room-validation-results/` 目录运行 `python3 verify.py`。脚本调用仓库已有的 `room_acceptance.compare`，单独解压本目录时缺少上级模块。脚本读取 [fixtures/reference/](fixtures/reference/) 中的 8 个参考 WAV 和 [results/board/](results/board/) 中的 8 个实测 WAV，复算误差并核对两份 CSV 中的哈希和帧数。PC 输出与板端输出字节相同，故仅保存一套 WAV。[PC 端测试](../test_room.py) 的 [补充记录](results/pc_numerical.json) 另含内核、命令行和衰减时间测试记录。

板端重跑时将本目录复制到可写目录，执行 `sh board.sh`。脚本运行八次文件处理，无需外接音源。将新输出目录带回电脑，在本目录运行 `python3 verify.py 新输出目录`，按误差和尾音判据复核新结果。请另存新批次，保留原始记录。

## 板端依赖

运行脚本从本次实验的组合脚本拆分。板端需要已部署的配套 ARM 程序、DSP 固件、HRIR、run-rpe.sh、checksums.sh、校验清单及系统 firmware_loader。默认发布目录为 `/home/root/dsp-realtime-multidir-timing`，可用环境变量 RELEASE 指定绝对路径。实测版本见 [release.sha256](release.sha256)。复核归档数据无需这些二进制文件。
