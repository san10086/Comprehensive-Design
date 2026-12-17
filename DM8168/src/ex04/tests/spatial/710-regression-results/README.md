# 710 方向回归记录

[完整终端日志](test_catalog_710.log)来自 Ubuntu 10.04 虚拟机中的 PC 端测试。原环境使用 Python 3.5.10 及本地兼容性调整，未将这些调整合并至主工程。测试复用上级目录的 Makefile、HRIR 检查脚本、C 自测程序及协议测试。

- HRIR 生成器的 5 项测试均通过。方向库覆盖 710 个方向、1420 个左右耳 WAV 文件，系数共 1454080 字节。
- 全库回归覆盖可变块长、卷积尾部、双声源相关处理及缓存与非法方向检查。日志列出的 18 组双声源用例最大误差为 1 LSB。
- 协议测试的 2 项用例均通过，含非法应答处理。

原始命令在 DM8168/src/ex04/tests/spatial 目录下执行。复测时将 PYTHON 改为本机解释器路径，输出保存到本地。

    make test-catalog PYTHON=/opt/python3.5.10/bin/python3.5 CFLAGS="-std=c99 -O2 -Wall -Wextra -pedantic" 2>&1 | tee test_catalog_710.log

固定方向的板端测试分别见[逐块耗时测试](../../dsp-block-timing/README.md)与[MATLAB 数值对照](../../dsp-matlab-validation/README.md)。
