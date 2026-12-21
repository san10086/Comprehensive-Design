# HRIR 数据与音频样本

- `mit_kemar/`：MIT KEMAR 原始库（1420 个方向 WAV 组成 710 组，10° 仰角步进 `-40°..+90°`，另有 11 个非方向响应 WAV；附带 `catalog.txt` 运行时清单）。数据不是临时缓存，必须随源码保存。
- `ku100/`：Neumann KU100 子集（源自英国约克大学 SADIE II Subject D1，Apache 2.0 协议；1156 个方向 WAV 组成 578 组，15° 仰角步进 `-90°..+90°`，原生 44.1 kHz / 16-bit 256 点零填充至 512 点，无重采样；附带 `catalog.txt` 与 `ATTRIBUTION.md`）。可通过 `tools/import_ku100.py` 重新离线导入。
- `original/`：早期 MATLAB 试听脚本与四个示例方向 HRIR。这四个小样本独立保留用于参考卷积测试，HRIR 生成器不再强制要求包含特定方向。
- 输入、旧格式反例和两份历史试听结果统一位于 `tests/spatial/`。原 `assets/hrir/original/` 的同名音频以及 `tests/test_44100.wav` 经 SHA256 核对完全重复，已去重。

在项目根目录运行 `python tools/generate_hrir.py --check` 可核对 `mit_kemar/` 与已生成的 `shared/hrir_catalog.h`、`dsp/dsp_spatial_coefficients.inc`，以及各 HRIR 库的 `catalog.txt`。运行 `python tools/generate_hrir.py --all-sets` 可为 `assets/hrir/` 下全部 HRIR 库重建 `catalog.txt`。

RPE 运行时通过 `EX04_HRIR_ROOT` 指定 HRIR 根目录（默认 `./hrir`），通过 `--hrir <名称>`（如 `--hrir mit_kemar`、`--hrir ku100`）或 `EX04_HRIR_SET` 选择具体 HRIR 库；执行 `./run-rpe.sh hrir-sets` 可查看可用库列表，`./run-rpe.sh directions --hrir <名称>` 可查看对应库的方向表。

MATLAB 试听脚本仍从 `original/` 目录执行，输入指向共享测试样本，输出写入 `tests/spatial/rendered_matlab_40e045.wav`，避免覆盖历史试听样本。精确 Q15 对照使用 [空间测试说明](../../tests/spatial/README.md) 中的独立脚本。
