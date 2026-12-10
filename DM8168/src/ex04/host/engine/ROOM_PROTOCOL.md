# 房间模式补充协议（当前握手为 RPE v5）

2026-12-05：当前完整配置为 4204 字节、版本 5，包含模式 14 单声源运动；模式 8 已停用。
房间模式语义沿用；运动控制和节点库布局见 [MOTION_PROTOCOL.md](MOTION_PROTOCOL.md)，ARM/DSP 必须配套发布。

基础套接字、会话、请求编号、波形和故障处理沿用 [PROTOCOL.md](PROTOCOL.md)。
本文定义模式 12/13；基础文档中“配置必定重置”和“停止不补尾音”仅适用于普通模式。
保留已有模式编号，已退役的 2、3、4、5、8 仍无效。2026-12-10 起，Qt 的“单声源空间定位”／“双声源空间定位”统一使用模式 12／13，包含方向、距离和房间控制；旧静态 CLI 模式 10／11 保留用于参考比较。

## 初始化与控制

```sh
./run-rpe.sh engine --mode 13 --a 32670 --b 32490 --room 2 --distance-a 10 --distance-b 80 --seconds 600
./app_host_rpe engine-ctl /tmp/ex04-engine.sock set-room 13 32670 32490 2 40 80
```

模式 12=`room`，13=`room-dual`；单源要求 B 方向为 -1。房间 0=干声、1=小房间、2=大厅。
距离在线路上传输整数十分位 10..80；默认房间 1，A/B 距离均为 10。
具名 `audio --algo room|room-dual` 入口也转入同一实时引擎，使用十进制距离和方向参数；
该入口不接受实时 WAV 保存，保存效果使用 file 模式。

```text
v1 SESSION ID set-room MODE A B ROOM DISTANCE_A DISTANCE_B
```

`set-room` 只接受模式 12/13，必须一次提供全部六项；普通 `set MODE A B` 保持不变且不接受房间模式。
整数参数、方向和范围在入队前校验。非法参数不改变原配置；一次只允许一个后端待处理请求，忙时返回 busy。
Qt 在客户端只保留一个最新目标，等待当前请求确认后提交；距离更新节流 100 ms，释放滑块时提交最终目标。
无确认时沿用基础客户端的 35 秒超时失败并停止策略，不盲目重发配置；目标参数不得当作已应用参数显示。

成功响应 `applied_sequence` 表示开始应用的采集块；距离仍需 50 ms 平滑，房间仍需 100 ms 过渡。
此编号不表示耳机播放时刻，也不表示过渡完成。

## 状态字段

所有控制状态和 ENGINE_FINAL 增加以下字段，基础 JSON 仍为 v1：

| 字段 | 含义 |
|---|---|
| room、distance_a、distance_b | 后端已接受的完整目标参数 |
| transition | 最近完成的 DSP 块结束时是否仍有距离或湿声过渡 |
| clipped_samples | 本次会话新模式最终 PCM16 饱和样本累计数，左右耳分别计数 |
| stop_frames | 正常房间模式停止生成的零输入淡出帧数，成功时 2205 |
| configure_calls、configure_total_us、configure_max_us | 配置尝试次数、累计及最大配置耗时；不含随后音频块的湿声过渡 |
| steady_max_us、steady_service_max_us | 无配置、断流重置且块前后均不处于过渡的最大处理/服务耗时 |

原 process_max_us/service_max_us 继续覆盖配置与过渡所在块。预算按实际帧数计算，短块也可能超预算。
processed/played 保持采集块计数；playback_frames 包含额外的 2205 停止帧，capture_frames 不包含这些帧。
正常停止先处理并播放已接收块，再播放淡出段；失败退出不承诺播放尾音。

## DSP 配置与处理结果

当前 RpeSpatialConfig 为 4204 字节，version=5；包含 roomPreset、distanceA、distanceB 及运动配置。
字段长度、FNV-1a 校验、方向和距离全部验证后才更新状态。ARM/DSP 必须配套发布，旧固件握手失败。

同模式、同方向且 HRIR 相同的房间配置保留 FIR、低通及房间历史。
仅改变距离时平滑增益、发送量和低通极点；改变预设时湿声淡出 2205 帧、清空旧湿声状态、淡入 2205 帧。
改变方向或声源数量沿用 HRIR 重载和 ARM 256 帧过渡；音频不连续时重置全部相关历史。
仅调房间或距离复用 ARM 已加载的 HRIR，不读取文件。

每块仍只有一次 RPE process。PCM 长度通过 out.bufSize 返回；沿用房间扩展的 ISPHDEC1_OutArgs.dataSize 遥测：
bit15 表示过渡，bit0..14 为本块削波样本数（最多 2048）。ARM 按 uint16 解释，旧模式返回 0。
该字段在真实 TI RPE 传输中的表现仍须随 ARM/DSP 配套构建和板端运行验证。
