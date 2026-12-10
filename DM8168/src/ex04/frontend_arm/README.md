# EX04 ARM 板端 Qt

2026-12-05：用户确认当前源码已通过验收。目标运行环境为 DM8168 ARM Linux、Qt 5.9.7；当前后端为 RPE v5。整套打包、交叉构建和固定路径安装见 [操作说明书](../docs/空间处理与Qt更新编译打包说明书_XFTP.md)。

## 界面与处理

| 页面 | 功能 |
|---|---|
| 控制台 | 上方并排声场／参数，下方居中的 I/L、I/R、O/L、O/R 四轨；拖动声源、滑块调参、冻结波形和真实运行统计 |
| 诊断 | 工作目录、日志、配置声明、离线验证报告、WAV 导入／对比／缩放／试听、链路自检和 System V IPC 示例 |

启动后直接使用板端处理；缺少程序、文件、声卡或 DSP 时报告失败。文件和采集格式为 44.1 kHz 双声道 PCM16。静态方向来自 710 方向库；单源默认前方，双源默认 A 左／B 右。

算法包括直通、左右交换、单声源空间定位、双声源空间定位和单源运动。2026-12-10 起，两个空间定位入口均集成方向、相对距离（1.0～8.0）及房间（干声／小房间／大厅），默认小房间、距离 1.0；倍速功能已移除。运动支持圆周／偏心圆、横穿、径向往返、40°斜圈和面前竖圈；后两项只显示周期、暂停、重新开始和房间。周期为 4～60 秒。

Qt 内部算法标识仍为 `spatial`／`dual`，文件命令映射至 `room`／`room-dual`，实时配置使用模式 12／13，参数变化自动提交。CLI 原有静态模式保留用于参考对比；“干声”仍有距离处理，不等同于旧静态算法。

文件处理支持保存 WAV 和结果试听；未选择保存时使用临时结果 WAV。实时处理调用独立引擎，不写 WAV；录音模式必须指定输出文件。时长 0 表示持续运行，最大 2147 秒。

2026-12-10：控制台合并及运动可视化已并入，详见[控制台说明](../docs/new/控制台合并与交互说明.md)。新增完整输出 PCM 的双耳 RMS 差、真实帧数预算及历史离线报告。确认后的布局采用单行底栏、输出右侧竖直差值条及对齐参数区；配置区加高时同步增加窗口高度，保持波形尺寸。新版本的 ARM／Qt、显示尺寸、性能和试听须重新验收。

## 波形与通信

实时波形使用 3 秒固定坐标扫屏，绘图区上限 960×400，4 Hz 更新。独立接收线程校验会话、序号和帧位置，以 256 包有界队列交接给界面。输入 I/L、I/R 共用输入量程，输出 O/L、O/R 共用输出量程，四轨时间轴一致。两组分别使用浅蓝、浅绿底色，L 深蓝、R 浅蓝；波形恢复为原有的不透明 min/max 逐列实线绘制，不增加外轮廓连线或浅色包络填充，弱化时间网格、突出零线和组间分隔。量程为 128～32768 PCM 单位的二倍分档，预留 20% 峰值余量；扩大量程立即生效，连续满足收缩条件至少 2 秒后每次缩小一档。冻结观察锁定两组量程，恢复后重新跟随实时数据。输出右侧仅显示 ×N，N 为输入量程除以输出量程，表示相对输入的额外显示倍率；纵轴仍为原始 PCM/32768 数值。该倍率不改变 PCM、播放、文件或右侧完整样本 RMS 电平差。有效静音绘线，缺包留白；隐藏页面继续接收。

暂停观察冻结最近窗口，可缩放、平移和查看游标；音频与接收继续运行。恢复后回到最新扫屏。WAV 由工作线程分块读取，并使用有界包络缓存。

`BoardBackend`、`PipelineRunner` 管理固件和音频进程；`EngineClient` 使用独立 AF_UNIX 控制／波形通道。参数修改等待后端确认，音频帧驱动运动相位。Linux 音频启动使用 `AudioProcess` 的 `EX04_POSIX_SPAWN_V1`，路径和参数独立传递。

正常启动沿用系统声卡状态，DM8168 默认继承 `EX04_CAPTURE_SWAP=1`。GUI 不修改混音器，不重复交换采样。详见 [控制协议](../host/engine/PROTOCOL.md)、[运动协议](../host/engine/MOTION_PROTOCOL.md) 和 [采集映射](../host/engine/CAPTURE_MAPPING.md)。

## 目录和构建

- `app/`：界面、WAV 读取、波形、引擎客户端及音频启动器。
- `ipc_peer/`：独立 Linux C 进程及 System V 信号量／共享内存示例。
- `tests/`：参数、UI、引擎客户端、生命周期及 IPC 回归。
- `build.sh`、`install.sh`：交叉构建和安装。
- `run-qt5.sh`：Qt5 HDMI／VNC 统一启动入口；`run-qt4.sh` 保留兼容入口。

单独构建前端时，在虚拟机中指定 ARM Qt qmake；完整更新使用主操作说明书。

```sh
cd /home/user/ex04/frontend_arm
BUILD_DIR="$PWD/build-qt597-arm" sh build.sh /home/qt_arm/qt5.9.7_install/bin/qmake
```

编译器及 sysroot 由 ARM Qt mkspec 决定，脚本检查 ARM ELF；不能使用虚拟机桌面 qmake 代替 ARM qmake。Qt4／其他平台的兼容入口不属于本次用户确认的 Qt5.9.7 验收范围。

## 板端启动

业务目录固定 `/home/root/ex04_syslink_dsp/release`。先校验成套产物，再停止占屏的 Matrix GUI；沿用已验证的显示固件和内存配置。

```sh
cd /home/root/ex04_syslink_dsp/release
sh checksums.sh check
./app_host_rpe engine --check
/etc/init.d/matrix-gui-e stop
./run-qt5.sh --display hdmi
```

启动命令二选一：`./run-qt5.sh --display hdmi` 使用 HDMI；`./run-qt5.sh --display vnc` 使用 1120×724、5900 端口的 VNC 虚拟显示。两种模式不同时显示同一界面；一次只运行一个业务 GUI。VNC 启动后，Windows 运行 `tools/deploy/start-vnc.cmd`，详见 [连接说明](../tools/deploy/VNC_BRIDGE.md)。

省略 `--display` 时沿用 `QT_QPA_PLATFORM`，未设置时默认 HDMI；显式参数优先于环境变量。`--display` 必须放在应用参数之前，例如 `./run-qt5.sh --display vnc --windowed`；`./run-qt5.sh --help` 查看启动帮助。

默认字体目录 `/home/root/ex04-fonts`，Qt 目录 `/home/qt_arm/qt5.9.7_install`，仍可用 `EX04_FONT_DIR`、`EX04_QT_DIR` 覆盖。启动脚本检查中文字体，设置插件、库及 fontconfig 环境；VNC 另检查 `libqvnc.so` 和监听端口，失败时退出，不自动终止占用进程。不使用纯 TCP 短连接探测旧 Qt VNC 插件。

默认全屏，调试可加 `--windowed`，最小界面 960×664，`--windowed` 默认 1120×724。WAV 路径指向板端文件系统，相对路径以业务目录为基准。切换显示模式前，先停止音频并等待 DSP 清理完成，点击界面“退出”，再用另一模式重启。只关闭 VNC 查看器不会退出板端 GUI；前台启动时，音频和 DSP 清理完成后也可在原终端按 Ctrl+C 结束。

2026-12-06 新增统一显示参数；本地检查不代替新版入口的板端启动、VNC 重连及音频共存验收。

## 本地回归

以下示例在具备桌面 Qt5、GCC 和 Python3 的 Linux 环境执行，产物使用独立构建目录。

```sh
cd /path/to/ex04/frontend_arm
BUILD_TARGET=desktop sh build.sh /usr/bin/qmake
mkdir -p build/tests build/ui-tests build/engine-tests
(cd build/tests && /usr/bin/qmake ../../tests/tests.pro && make -j2)
EX04_IPC_PEER="$PWD/build/bin/ex04_ipc_peer" ./build/tests/test_frontend_arm
(cd build/ui-tests && /usr/bin/qmake ../../tests/ui.pro && make -j2)
QT_QPA_PLATFORM=offscreen EX04_PROJECT_ROOT="$(cd .. && pwd)" ./build/ui-tests/test_ui
(cd build/engine-tests && /usr/bin/qmake ../../tests/engine-client.pro && make -j2)
./build/engine-tests/test_engine_client
python3 tests/test_ipc_peer.py
python3 tests/test_host_stop.py
```

历史测试输出和截图见 [验证记录](VALIDATION.md)；本地 mock 与桌面测试的覆盖范围按各测试说明理解。

运动参数数值框修复：无按钮滑块编辑框使用独立样式，周期显示秒、朝向显示度，支持滑块与数值输入双向同步；普通时长框继续保留增减按钮。
