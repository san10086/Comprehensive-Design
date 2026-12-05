# Capture channel mapping (2026-12-03)

DM8168 构建默认在 ARM 采集入口交换每帧 L/R，其他平台默认不交换。
启动前设置 `EX04_CAPTURE_SWAP=0|1` 可覆盖；空串及其他值拒绝，`--check` 同样检查。
配置只解析一次，不支持运行中切换。日志 `CAPTURE_MAPPING swap=1 source=platform`
（或 `source=environment`）报告实际设置；状态与 `ENGINE_FINAL` 新增整数
`capture_swap`（0/1），其余 v1 字段含义不变，不改 RPE 协议。

成功读取的实际帧在进入处理/波形队列前校正一次，读取失败或无数据不处理。
波形输入及双源 A/B 使用校正后的逻辑左右；文件渲染、DSP 和播放缓冲不交换。
独立录音和旧实时管线也在上层采集回调中执行相同校正，保留 ALSA 模块接口。
Qt 在启动固件前校验环境变量，后端独立解析并实际交换。
P2 保持同侧输入，P4 交叉输出由用户维护，启动器不修改混音器。

板端输入和输出维护分别使用 [audio-input-p2.sh](../../tools/rpe/audio-input-p2.sh) 与 [audio-output-p4.sh](../../tools/rpe/audio-output-p4.sh)；执行前停止所有音频任务，正常启动不自动修改混音器。
