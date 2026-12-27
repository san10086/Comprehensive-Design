"""Compile the course report using the supplied figures. Run from any working directory."""
from pathlib import Path
import os
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
BUILD = HERE / "build"


def main():
    BUILD.mkdir(exist_ok=True)
    env = os.environ.copy()
    env.setdefault("TECTONIC_CACHE_DIR", str(BUILD / "tectonic-cache"))
    if shutil.which("tectonic"):
        command = ["tectonic", "--keep-logs", "--keep-intermediates", "--outdir", str(BUILD), "main.tex"]
        subprocess.run(command, check=True, cwd=HERE, env=env)
    elif shutil.which("latexmk"):
        subprocess.run(["latexmk", "-xelatex", "-interaction=nonstopmode", "-halt-on-error",
                        "-outdir=build", "main.tex"], check=True, cwd=HERE, env=env)
    else:
        raise SystemExit("Install Tectonic or XeLaTeX/latexmk to compile the report.")
    target = HERE / "course-report.pdf"
    shutil.copy2(BUILD / "main.pdf", target)
    print(f"Report: {target}")


if __name__ == "__main__":
    main()
