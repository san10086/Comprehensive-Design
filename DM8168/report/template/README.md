# 第63组空间音频系统课程报告

报告题目：**基于 DM8168 ARM/DSP 异构平台的实时空间音频系统设计、实现与验证**。

主入口为 `main.tex`，`main_multifile.tex` 指向同一文档。封面、章节、摘要和参考文献均已替换为本组课程项目内容，沿用 `thesis-uestc.cls` 的章节、公式、表格与中文排版。

## 正文结构

1. 项目目标与工程约束
2. 系统总体架构与关键技术选型
3. 空间音频算法设计与 DSP 实现
4. 实时音频引擎与 Qt 交互设计
5. 关键工程问题的定位与修正
6. 测试设计、实验结果与分析
7. 工作总结与后续改进

附录给出运行入口、关键接口与实验材料索引。正文以本小组口吻展开设计依据、实现方法和实验分析。

## 编译

需要 Python（Matplotlib、NumPy）与 Tectonic，或 XeLaTeX / latexmk。Windows 使用宋体、黑体和 Times New Roman；其他平台按模板字体配置设置。

```powershell
Set-Location 'D:\develop\vscode\projects\ex04\report\template'
python build_report.py
```

输出为 `course-report.pdf`；构建日志及中间文件位于 `build/`，Tectonic 宏包缓存也保存在该目录。首次运行 Tectonic 时会下载所需宏包。

已有图表时，也可直接编译：

```sh
latexmk -xelatex -interaction=nonstopmode -halt-on-error -outdir=build main.tex
```

## 文件组织

- `report-config.tex`：标题、小组、日期、图表样式与页眉。
- `chapter/`：七章正文。
- `misc/`：封面、中英文摘要及附录。
- `reference.bib`：技术参考资料。
- `build_figures.py`：从实际 HRIR、轨迹公式及阶段实验记录生成图表。
- `build/figure-data-manifest.json`：图表输入的 SHA256 及绘图数值。

模板原有的示例 PDF 和未引用的演示文件保留供排版查阅，当前报告只编译 `main.tex` 所列内容。类文件和参考文献样式保留原作者与许可证声明。

## 写作参考

报告结构借鉴了以下资源中的设计取舍、主张与证据对应、实验条件完整呈现等方法：

- [Research-Paper-Writing-Skills](https://github.com/Master-cai/Research-Paper-Writing-Skills)
- [AI-Research-SKILLs](https://github.com/Orchestra-Research/AI-Research-SKILLs)
- [research-writing-skill](https://github.com/Norman-bury/research-writing-skill)

项目技术数据与实验结果来自当前源码及附录所列记录。
