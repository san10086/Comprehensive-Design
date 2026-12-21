# 实时引擎接口（控制／波形 v1，RPE v5）

目标：DM8168 / EZSDK 5.05 / RPE 1.00.00.12。引擎通过 `app_host_rpe engine` 启动；
固件生命周期由 `run-rpe.sh engine ...` 或 Qt 任务流程管理。当前 Qt 已接入本接口；
RPE 握手／配置为 v5，本文控制及波形 JSON envelope 保持 v1。
房间与运动的配置、状态和历史保留规则见 [ROOM_PROTOCOL.md](ROOM_PROTOCOL.md)、[MOTION_PROTOCOL.md](MOTION_PROTOCOL.md)。

## 进程入口

```
./run-rpe.sh hrir-sets
./run-rpe.sh directions --hrir ku100
./run-rpe.sh engine --seconds 0 --hrir ku100 --mode 10 --a 32400 --socket /tmp/ex04-engine.sock
./app_host_rpe engine-ctl /tmp/ex04-engine.sock status
./app_host_rpe engine-ctl /tmp/ex04-engine.sock set 10 32490 -1
./app_host_rpe engine-ctl /tmp/ex04-engine.sock stop
```

`--seconds` 为 0..2147，0 表示持续运行；默认模式 0。可用 `--hrir NAME`（如 `mit_kemar`、`ku100`，默认 `mit_kemar`）指定本次会话使用的 HRIR 库（会话级选择，运行中保持不变）。可用 `--capture` / `--playback`
选择 ALSA 设备（默认 `default`），`--timeout-ms` 为 100..30000，默认 2000。
初始化单独使用 `--startup-timeout-ms`（100..60000，默认 15000），
给任务一 SDK 的 DSP 队列发现等待（最多约 9.9 秒）留出余量；不放宽运行中调用的超时。
`--check` 仅校验参数，不打开声卡、套接字或 RPE。文件输入输出仍使用原有 `file` 命令。
实时入口不写 WAV；波形 JSON 用于观察，不是可恢复的全速录音。

| 模式 | 参数 |
|---|---|
| 0 直通、1 交换 | A=B=-1 |
| 10 spatial | A 为合法方向码，B=-1 |
| 11 dual | A、B 均为合法方向码；左右输入分别作为两个声源 |
| 12 room、13 room-dual | 方向规则同单／双源，额外提供房间和距离；使用 set-room |
| 14 motion | 轨迹决定方向；启动使用运动选项，运行中使用 set-motion |

模式 2、3、4、5、6、7、8、9 已退役；倍速计算、旧固定方向兼容入口及 orbit 均已移除。方向码为 `360*(elevation+90)+azimuth`，必须在
当前选中 HRIR 库的 `directions --hrir <NAME>` 输出项内（如 `mit_kemar` 710 项、`ku100` 578 项）。例如 0e000 为 32400，0e090 为 32490。
`set` 每次提供完整配置，不继承未提供字段。

## 控制数据报

AF_UNIX / SOCK_DGRAM。服务端路径必须为绝对路径，少于 108 字节，权限 0600。
启动遇到已有路径直接失败；正常退出和 DSP watchdog 退出删除本次绑定路径。
SIGKILL/断电无法清理；确认没有旧进程后才可人工清理残留套接字。
客户端须绑定自己的文件路径；匿名客户端、含 NUL 或至少 512 字节的数据报直接丢弃。

请求为单行 ASCII：

```
v1 - 1 hello
v1 SESSION 2 status
v1 SESSION 3 set MODE A B
v1 SESSION 4 watch /absolute/wave.sock
v1 SESSION 5 unwatch
v1 SESSION 6 stop
```

ID 为 1..2147483647。`hello` 返回新会话标识，其余请求必须匹配本次会话。
响应是 UTF-8 JSON，含 `v/session/id/ok/event/state` 和下述统计。
`engine-ctl` 自动完成握手，再发送指定命令；无需板端 Python。

- `hello/status/watching/unwatched`：相应请求已处理。
- `applied`：RPE 已确认配置，`applied_sequence` 指明首先采用新配置的捕获块。
  输出队列中更早的块仍可能尚未播放；不能把该 ACK 当成扬声器已切换。
- `hrir_rejected`：本地 HRIR 读取或校验失败，旧配置继续运行。
- `busy`：已有一个待处理配置；`not_running`：启动中、停止中或失败。
- `invalid_request/stale_session`：请求被拒绝；`dsp_failed`：RPE 配置失败，会话终止。
- `stop_accepted`：停止已接收；尚未排空音频。`canceled`：尚未生效的配置因停止取消。

控制每轮最多处理 8 条；最多一个未确认配置。响应发送也不阻塞音频，发送失败计入
`reply_dropped`。客户端应限制未完成请求数、设置超时并检查子进程退出；ID 用于关联，
不提供去重缓存。ACK 丢失时先查状态，不盲目重发 `set`（重发会再次重置历史）。
进程断开或波形客户端消失时，音频继续；需要停止必须发送 `stop` 或 SIGINT/SIGTERM。

## 波形数据报

客户端先绑定独立的 AF_UNIX 数据报套接字，再 `watch PATH`；一个会话仅支持一个订阅者。
控制回复和波形接收使用不同套接字。每处理块最多一条 JSON，小于 4096 字节：

```
{"v":1,"session":"PID-TIME","sequence":7,"frame":6144,"epoch":0,
 "frames":1024,"rate":44100,"step":16,"count":64,
 "pcm":[inL0,inR0,outL0,outR0,inL16,inR16,outL16,outR16,...]}
```

PCM 来自本次实际输入及处理后、过渡后的输出，单位为有符号 PCM16。
每 16 帧取一个样本，短块向上取整，最多 64 组；仅供绘图，不作音频或数值参考。
`sequence` 从 1 开始，包含被丢弃的新输入块；`frame` 是已读取输入的累计帧位置。
队列丢块会留下序号/位置缺口；ALSA overrun 丢失的准确帧数未知，不能从 `frame` 推算。
`epoch` 在队列丢块或 capture xrun 后递增；下一接受块会重置滤波历史。
新会话必须清空旧波形。发送 EAGAIN、订阅者消失等仅计 `wave_dropped`，不等待、不重试。
接收端也应保持有界队列，只绘制最新帧。

波形查看器：`app_host_rpe engine-tap /tmp/ex04-wave.sock 10 3`，
绑定后先暂停 3 秒，再打印收到的数据，10 秒后退出并删除套接字。
另一个终端执行 `engine-ctl ... watch /tmp/ex04-wave.sock`。

## 音频、过渡与停止

声卡严格采用 44100 Hz / PCM16 LE / 双声道交织，period 必须为 1024，ALSA buffer
继续请求 4096 帧，允许协商至 2048..16384 帧并打印实际值；无法满足就失败，不静默改变采样率。
DM8168 的 default PCM 实测返回 16384。此值是声卡缓冲容量，四槽应用队列不变；
16384/44100 约为 371.5 ms 的容量，不代表实测端到端延迟。实时性仍需板端单独测量。
采集/播放均非阻塞。采集先检查可读帧数达到 1024 再读，仍接受驱动实际短读；播放接受部分写入。
软件 avail_min=1024，播放启动阈值=2048，运行中 stop_threshold 为实际缓冲容量，保留欠载检测。
四个固定槽包含等待处理、DSP 正在处理和等待播放的块。
满时丢弃最新输入，保留已接受块顺序，计数并在下次连续性断开时重置 DSP。

只有工作线程调用 RPE（初始化、配置、处理、重置、关闭）。配置在下一处理块前生效，
普通模式切换清除卷积历史，旧尾部舍弃；房间／运动满足保留条件时按补充协议更新历史。
需要重置的切换接着用 256 帧将上一输出的末样本线性过渡到新输出：
`(held*(256-i) + new*i)/256, i=0..255`，随后直接使用新输出。
这是末样本保持与新输出的过渡，不是两个持续卷积实例间的交叉淡化。
队列丢块/capture xrun 后采用同一过渡策略。无状态切换期间的板端听感仍需试听。

正常停止不再采集，排空已接受块。普通实时模式不补 511 帧卷积尾部；
房间／运动模式先按补充协议生成 2205 帧停止淡出。随后非阻塞排空 ALSA，关闭资源。
最后一次写入后才将 stop_threshold 设为 boundary，避免旧插件在尾帧自然播完时进入普通欠载状态。
先请求 ALSA drain；若返回 EAGAIN，则检查状态、delay 和可写容量。
SETUP 表示已完成；旧插件仍 RUNNING 时，只有 delay<=0 且整个缓冲可写才停止设备。
未达到播放启动阈值的短尾部会显式启动并等待播完；排空不写静音、不提前丢弃待播帧。
排空仍受原 timeout 限制，记录 ENGINE_DRAIN_WAIT、ENGINE_PCM_DRAIN_FAILED 或 ENGINE_DRAIN_DONE。
ALSA capture/playback EPIPE 尝试 prepare 恢复，分别计数；其他错误立即失败。
任一端超过 timeout 无帧进展、累计超过 1000 次 xrun 或 drain 超时也失败。
失败时丢弃尚未播放的排队块，关闭声卡、RPE 和套接字，再由 runner 停止固件。

尚无经实际 SDK 确认的 RPE 调用取消接口。RPE 初始化超过 startup-timeout，
或初始化成功后的配置/处理/关闭超过 timeout 时，
主线程记录 `ENGINE_DSP_TIMEOUT`，删除自身控制套接字，直接退出 124，
不释放仍被挂起调用使用的共享内存。runner 随后停止 DSP；此路径不承诺用户态释放完成。
实际 TI 驱动/SharedRegion 回收、固件停止和再次启动必须板端验证。
若固件停止失败，runner 保留 `.rpe-run.lock` 并拒绝下一次启动；确认停止后才能人工清理锁。

## 统计与验收边界

控制响应及最终 `ENGINE_FINAL JSON` 包含 captured/processed/played/dropped、
capture_frames/playback_frames、wave_dropped/reply_dropped、capture_xruns/playback_xruns、
queue_high_water（最多4）、process_total_us/process_max_us、over_budget、history_resets、
service_max_us/service_over_budget、elapsed_us、input_to_write_max_us。
块数与帧数分别统计。平均处理耗时为 process_total_us/processed；
process 仅计 RPE 处理，service 还包括本块配置/重置及过渡。
预算按实际块长度计算，1024 帧为约 23.22 ms。
input_to_write 是捕获返回至最后一次 ALSA write 接受的时间，不含完整声卡/声学延迟。
elapsed 包含初始化和排空，不能直接用整段帧数/elapsed 当作稳定段采样率。

本机模拟不证明真实声卡、TI ABI、缓存、固件或实时性通过；见任务二部署与验收文档。
