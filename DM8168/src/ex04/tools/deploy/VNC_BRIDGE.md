# Windows VNC 兼容转发

本次 Qt5.9.7 的 GUI 已能在板端绘制中文和波形，但 TigerVNC 1.16.2 直接连接时发生黑屏，固定 256 色参数也未能稳定解决。本机转发在握手后显式发送服务端像素格式，再转发查看器数据。用户已确认全彩中文、波形，以及正常关闭查看器后重新连接均正常。

## 日常启动

1. 板端先运行 GUI：

   ```sh
   cd /home/root/ex04_syslink_dsp/release
   ./run-qt5.sh --display vnc
   ```

2. Windows 双击本目录 `start-vnc.cmd`。它使用已有的 Python 3 启动后台转发，再打开 TigerVNC。重复启动会复用已有转发，不会重复占用 5901。

本机实际查看器为 `E:\课程资料\综设Ⅱ\vncviewer64-1.16.2.exe`。更换安装位置时修改 `start-vnc.ps1` 的 `ViewerPath` 默认值；板端 IP 改变时修改 `vnc-qt597-bridge.py` 的 `--target` 默认值。

查看器连接 **127.0.0.1::5901**，转发连接 **192.168.1.21:5900**。`FullColor=1`、`AutoSelect=0`、`PreferredEncoding=Raw`、`Shared=1` 已由启动脚本设置。启动脚本会打开可见查看器，转发进程在后台运行。

启动脚本已附带查看器连接参数，不依赖 `delivery/` 中的旧配置文件。手动打开查看器时先确认本机转发正在运行，再连接 `127.0.0.1::5901`。板端已有 GUI 或 VNC 服务时先正常退出，避免同时占用业务进程或端口。

`run-qt5.sh` 是统一入口：`--display hdmi` 使用 HDMI，`--display vnc` 使用 VNC 虚拟显示，不自动镜像 HDMI。显式 `--display` 优先于 `QT_QPA_PLATFORM`；省略时沿用该环境变量，未设置则默认 HDMI。将显示参数放在应用参数之前，如 `./run-qt5.sh --display vnc --windowed`。旧 `run-gui-vnc.sh` 仅作兼容包装，需搭配本轮更新的 `run-qt5.sh`。

VNC 模式在启动前检查插件及端口；`PORT_BUSY=5900` 时检查现有 GUI／服务，不自动杀进程。只读查看监听可在板端执行 `netstat -lnt`，不要使用 `Test-NetConnection` 等纯 TCP 短连接探测这套旧插件。

## 退出与切换

1. 在 GUI 中停止音频，等待任务结束和 DSP 清理完成，再点击界面“退出”。
2. 关闭 Windows 查看器。只关闭查看器不会停止板端音频或退出 GUI。
3. 要恢复 HDMI，在板端固定运行目录执行 `./run-qt5.sh --display hdmi`；需要 VNC 时重新执行 `./run-qt5.sh --display vnc`，再打开查看器。

上述命令以前台运行，终端应保持打开；确认音频及 DSP 已清理后，也可在原终端按 Ctrl+C 结束 GUI。显示模式切换需要退出并重新启动 GUI。

## 排错及范围

- 转发日志：`frontend_arm/build-desktop/vnc-bridge.log`，错误日志：同目录 `vnc-bridge-error.log`。日志仅记录协议格式、编码类型和数据字节数，不记录键盘或剪贴板内容。
- 板端 GUI 退出后，需要重新启动 GUI，再打开查看器；本机转发不会自动启动板端进程。
- `PORT_BUSY=5901` 表示存在无法由当前 PID 文件识别的监听程序。核对本机进程后处理，不对未知进程自动结束。
- 这次没有重编译或修补板端 Qt 插件。转发仅支持已验证的 RFB 3.3、None 安全类型和真彩格式，且只监听本机回环地址。不要用纯 TCP 探测直接测试旧 Qt VNC 插件。

既有验证包括：本机模拟服务的分片握手、格式初始化顺序和双向数据完整性；实际板端完整画面和中文；用户确认全彩界面正常；关闭查看器、改用正式启动脚本后的重连再次正常。历史记录位于完整本机目录的 `docs/evidence/arm-build-2026-11-01/README.md`，精简交付不保证包含该记录。2026-12-06 新增统一启动参数，本轮未重新执行 VNC 硬件验证；新版入口的两种显示启动、重连、音频持续运行和内存余量须在板端分别验收。
