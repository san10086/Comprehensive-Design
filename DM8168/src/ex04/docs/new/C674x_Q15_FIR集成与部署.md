# C674x Q15 FIR

2026-12-05：用户确认当前源码已通过验收。空间卷积使用 `EX04_Q15_FIR_C674X_V1`，已替代旧 FFT 实现；构建与部署使用 [当前操作说明书](../空间处理与Qt更新编译打包说明书_XFTP.md)。

## 现行实现

`dsp/dsp_spatial.c` 使用反序 Q15 HRIR、跨块输入历史和 C674x MPY2 内核。单／双源保持各自输入历史，混合完成后统一舍入和饱和；房间模块使用未饱和浮点输出。静态模式保留精确方向选择，运动通过节点滤波器混合实现连续变化。

- `host/rpe/hrirLoader.c` 加载运行时系数；`dsp/rpe/RpeSpatial.c` 负责协议和算法状态。
- `tools/rpe/prepare_sdk.py` 将现有源码放入隔离 SDK 副本。
- `tools/rpe/build_q15.py` 经 EZSDK 顶层入口构建 ARM／DSP release。
- `tools/rpe/stage_release.py` 检查 ELF 架构、源码哈希、DSP map 和实际 release 汇编中的 MPY2 指令，并拒绝残留 FFT 或旧 orbit 符号。
- `tools/rpe/build_full.sh` 在后端基础上构建 Qt，生成成套运行包。

SysLink 对照路径使用生成的内嵌系数；当前 RPE 路径在运行时下发 HRIR，不能混用镜像。

## 数值回归

```sh
make hrir-check
make -C tests/spatial test test-catalog
```

测试检查原始 HRIR、710 方向、跨块一致性、双源混合、舍入、饱和及外部系数路径。输入和参考样本仍保留，生成的可执行文件和缓存可重建。

细节见 [空间测试](../../tests/spatial/README.md)、[RPE 回归](../../tests/rpe/README.md) 和 既有本地证据（本机维护源：`docs/evidence/q15-main-2026-12-03/README.md`，未随仓库附带）。历史 FFT 研究资料按原日期理解，不作为当前算法说明。
