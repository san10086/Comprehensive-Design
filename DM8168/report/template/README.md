# 第63组空间音频系统综合项目报告

报告题目：**基于 DM8168 ARM/DSP 异构平台的实时空间音频系统设计、实现与验证**。

主入口为 `main.tex`，`main_multifile.tex` 指向同一文档。本报告在沿用 `thesis-uestc.cls` 排版样式的基础上，按综合项目报告结构组织封面、摘要、七章正文、参考文献、致谢与附录。

## 编译与阅读

在本目录运行以下命令，或在 Windows 下双击 [一键编译报告.cmd](一键编译报告.cmd)。

~~~powershell
python build_report.py
~~~

需要 Python 3 和 Tectonic，或 Python 3、latexmk 和 XeLaTeX。Windows 字体使用宋体、黑体及 Times New Roman。Tectonic 首次运行可能需要联网获取宏包，默认缓存目录为 `build/tectonic-cache/`，也可用环境变量 `TECTONIC_CACHE_DIR` 指向现有缓存。

编译脚本直接使用 [pic/](pic/) 中的矢量图和截图。无需测试数据、音频库、NumPy 或 Matplotlib。生成的 `course-report.pdf` 和 `build/` 中间文件留在本机。命令行运行 Windows 脚本时可加 `--no-open` 关闭自动打开 PDF 的行为。

## 正文结构

1. 复杂工程问题归纳与可行性研究
2. 系统方案设计
3. 系统实现
4. 测试环境构建与系统测试
5. 知识技能学习情况
6. 分工协作与交流情况（按五项工程职责与交叉检查整理）
7. 总结与展望

后置包含参考文献、致谢及附录 A（运行入口、关键接口与实验材料索引）。封面采用小组综合项目样式，已填第63组，成员及学号、学科专业、指导老师与学院信息可在 `report-config.tex` 顶部统一填写。

## 图表与实验记录

第四章汇总双库数值比较、声道录音、实时控制和 Qt/VNC 测试。第七章的丢块图按已处理块数对齐。附录 A 的材料索引说明实验依据，原始音频、日志、统计表和历史 JSON 单独保存。

仅需重新绘制图表时，安装 NumPy 和 Matplotlib，并在 [项目源码目录](../../src/ex04/) 下备齐以下输入。

- `assets/hrir/` 中的两套 HRIR 库
- `report/material/20261224-ku100-v1/` 中的实验归档及校验索引
- `report/template/data/` 中的 `stable01-analysis.json` 和 `numerical-report.json`

在本目录运行 `python build_figures.py` 会更新 `pic/` 中的 13 幅矢量图和 7 张截图，并写入 `build/figure-data-manifest.json`。核对图表后再编译报告。类文件和参考文献样式保留原作者及许可证声明。
