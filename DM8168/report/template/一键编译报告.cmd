@echo off
setlocal
chcp 65001 >nul
pushd "%~dp0" || exit /b 1
python build_report.py
if errorlevel 1 (
    echo 编译失败，请检查 Python、Tectonic 或 latexmk 以及上方日志。
    if /i not "%~1"=="--no-open" pause
    popd
    exit /b 1
)
if /i not "%~1"=="--no-open" start "" "%CD%\course-report.pdf"
popd
exit /b 0
