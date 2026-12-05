# 文档索引

当前源码保留 ARM 板端 `frontend_arm/`、host/DSP 音频链路及完整 MIT KEMAR 方位库。历史证据、课件、汇报和清理记录已从当前源码仓库移除。

| 用途 | 入口 | 内容边界 |
|---|---|---|
| 项目结构、命令和算法 | [项目 README](../README.md) | 源码接口与构建入口 |
| 更新、交叉编译、打包、部署 | [XFTP 操作说明书](空间处理与Qt更新编译打包说明书_XFTP.md) | 构建、传输和显示配置 |
| 环境配置原理与排查 | [环境配置报告](arm-qt-environment-setup-report.md) | 历史三端、SDK、显示与内存配置 |
| 无屏验证与早期探针排查 | [无屏验证路径](arm-qt-headless-validation.md) | 历史 Qt4/Qt5 环境排查 |
| 早期独立 VNC 探针流程 | [探针说明](qt5-vnc-probe-runbook.md) | 历史流程；独立源码及归档已移除 |
| Windows 查看器兼容转发 | [VNC 转发说明](../tools/deploy/VNC_BRIDGE.md) | 日常启动与连接 |
| Qt 界面、IPC 与测试 | [ARM Qt README](../frontend_arm/README.md) | 前端接口与测试方法 |
| 显示与 DSP 共存 | [共存测试方案](qt-syslink-coexistence-test.md) | 历史测试方案参考 |
| 实时引擎控制及波形 | [引擎协议](../host/engine/PROTOCOL.md) | 控制请求、状态及波形数据 |
| 距离与房间感 | [房间协议](../host/engine/ROOM_PROTOCOL.md) | 模式、距离和房间配置 |
| 单声源运动 | [运动协议](../host/engine/MOTION_PROTOCOL.md) | 轨迹、参数、状态和资源 |
| 采集左右映射 | [采集协议](../host/engine/CAPTURE_MAPPING.md) | 输入校正及手动维护入口 |
| ALSA 模块来源 | [承接记录](alsa-integration-history.md) | 历史模块交付映射 |

2026-12-05 用户已确认当前源码通过验收。文档中的早期测试结果按原记录日期理解；本仓库不再提供对应的日志、截图和验证归档。
