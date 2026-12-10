# 文档索引

2026-12-05：用户确认当前源码已通过验收。本目录为小组仓库精简副本，证据和音频素材保留在本机维护源。首次阅读建议按“项目概览 → 目录与实现 → 部署 → 使用”的顺序。本文列出现行入口；`evidence/` 中的原始日志按产生时的版本理解。

| 用途 | 入口 |
|---|---|
| 项目概览与快速入口 | [项目 README](../README.md) |
| 目录职责、实现、算法与协议版本 | [目录与当前实现](目录与当前实现.md) |
| Qt、CLI、接线、音源及常见问题 | [使用手册](使用手册.md) |
| 修改、回归、音频保管与小组 Git | [维护与测试](维护与测试.md) |
| 当前源码打包、构建、安装和板端启动 | [Xftp 操作说明书](空间处理与Qt更新编译打包说明书_XFTP.md) |
| 当前架构与已完成任务 | [架构说明](new/最终演示架构与任务.md) |
| 控制台布局、动态操作、真实统计及历史报告 | [控制台合并与交互](new/控制台合并与交互说明.md) |
| Qt 界面、进程和测试 | [ARM Qt](../frontend_arm/README.md)、[验收状态](../frontend_arm/VALIDATION.md) |
| 实时引擎控制与波形 | [控制协议](../host/engine/PROTOCOL.md)、[引擎使用](new/任务二_实时音频引擎部署与测试.md) |
| RPE 文件渲染 | [离线渲染](new/任务一_RPE离线渲染实施与验收.md) |
| 单／双声源空间定位（含距离与房间） | [算法说明](new/距离与房间感模拟_实现与验收.md)、[房间协议](../host/engine/ROOM_PROTOCOL.md) |
| 单声源运动与偏心 | [运动说明](new/单声源运动_实现与板端Qt验收.md)、[偏心圆周](new/偏心圆周_实现与部署.md)、[运动协议](../host/engine/MOTION_PROTOCOL.md) |
| 固定三维圆周 | [几何与渲染](new/固定三维圆周_实现与部署.md) |
| Q15 FIR | [实现说明](new/C674x_Q15_FIR集成与部署.md)、[空间回归](../tests/spatial/README.md) |
| P2 输入、P4 输出和系统恢复 | [左右映射](new/P2_P4左右映射校正.md)、[P2 持久化](new/P2线路输入持久化.md) |
| Linux 低内存音频启动 | [启动器说明](new/Qt低内存启动与OOM修复.md) |
| RPE 回归 | [测试说明](../tests/rpe/README.md) |
| Windows VNC 连接 | [连接说明](../tools/deploy/VNC_BRIDGE.md) |

源码归档由打包脚本生成到根目录 `delivery/`；该目录可能尚未创建，不是阅读或构建前提。音频原始素材及恢复的 12 份测试 WAV 保留在本机 `tmp/audio/`，用法见[使用手册](使用手册.md#6-本机测试音频)。

下面的环境研究和原始证据链接面向完整本机目录；精简源码包仅选择其中部分材料，未随包附带的历史记录不影响当前操作手册。

环境搭建资料保留于 [ARM Qt 环境报告](arm-qt-environment-setup-report.md)、[无屏验证](arm-qt-headless-validation.md)、[VNC 探针](qt5-vnc-probe-runbook.md) 和 [显示／DSP 共存](qt-syslink-coexistence-test.md)。其中的早期 SysLink、Qt4、探针及旧包命令用于环境研究，当前业务部署统一使用上表的操作说明书。

历史原始记录保留于 `evidence/`，包括 ARM 构建（本机维护源：`docs/evidence/arm-build-2026-11-01/README.md`，未随仓库附带）、RPE 板端（本机维护源：`docs/evidence/rpe-deployment-2026-11-30/README.md`，未随仓库附带）、房间感（本机维护源：`docs/evidence/room-2026-12-03/README.md`，未随仓库附带）、三维圆周（本机维护源：`docs/evidence/motion3d-2026-12-04/README.md`，未随仓库附带）。本次不改写原始实验数据。

中期汇报稿和 ALSA 来源记录（本机维护源：`docs/alsa-integration-history.md`，未随仓库附带） 保留为研究材料，不作为当前功能或待办清单。
