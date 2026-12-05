# RPE 离线渲染

2026-12-05：用户确认当前源码已通过验收。当前 RPE v5；本文保留现行语义，构建和安装统一使用 [操作说明书](../空间处理与Qt更新编译打包说明书_XFTP.md)。

## 处理与接口

`host/app/main.c` 解析 WAV 和算法参数，`host/rpe/` 建立会话、从 HRIR 库读取系数并通过 RPE 下发；`dsp/rpe/` 调用生产 Q15 FIR、房间和运动实现。

- 输入为 44.1 kHz 双声道 PCM16，常规处理块 1024 帧，最后短块按实际帧数处理。
- 单源使用左右平均输入，双源保留左=A、右=B，各以 0.5 权重混合到双耳输出。
- 静态方向从 710 方向库精确选择；ARM 下发系数，更换合法系数无需重编 DSP。
- 运动模式预加载 120 节点库，支持原水平轨迹和新增固定三维圆周。
- 干声卷积补尾 511 帧；房间模式按静音判据输出尾音，达到保护上限仍未安静时返回失败。
- 系数包校验版本、长度和 checksum；ARM／DSP 不匹配时拒绝启动。

## 板端使用

在固定运行目录先校验成套产物，再选择独立结果目录。不与 GUI 音频任务并发运行。

```sh
cd /home/root/ex04_syslink_dsp/release
sh checksums.sh check
EX04_RESULTS=$(mktemp -d ./offline.XXXXXX)
./run-rpe.sh file --input input.wav --output "$EX04_RESULTS/right.wav"   --algo spatial --elevation 0 --azimuth 90 > "$EX04_RESULTS/render.log" 2>&1
```

双源使用 `--algo dual --a-elevation E --a-azimuth A --b-elevation E --b-azimuth A`。距离／房间和运动选项见 [房间说明](距离与房间感模拟_实现与验收.md)、[运动协议](../../host/engine/MOTION_PROTOCOL.md)。

`tools/rpe/board-acceptance.sh` 执行固定参考渲染，`verify_offline.py` 生成参考并比较输出。结果写入独立目录，失败后保留日志及 WAV。短参考用于数值比较，方向和运动另用长音频试听。

历史真实板端和数值记录见 RPE 部署证据（本机维护源：`docs/evidence/rpe-deployment-2026-11-30/README.md`，未随仓库附带），本地 mock 边界见 [测试说明](../../tests/rpe/README.md)。旧任务一包、诊断补丁及其哈希保留在交付目录，不用于覆盖当前源码。
