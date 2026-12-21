#!/usr/bin/env python3
"""Create a small RPE source archive; no credentials, SDKs or binaries."""
import argparse
import hashlib
import io
from pathlib import Path
import tarfile
ROOT = Path(__file__).resolve().parents[2]

def package(tag, rpe_only=False):
    if not tag or any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_' for c in tag):
        raise ValueError('tag may contain only letters, digits, - and _')
    paths = {ROOT / name for name in ['README.md', 'makefile', 'products.mak', 'run.sh', '.gitignore',
             'tools/generate_hrir.py', 'tools/import_ku100.py', 'assets/hrir/README.md',
             'docs/README.md', 'docs/空间处理与Qt更新编译打包说明书_XFTP.md',
             'docs/目录与当前实现.md', 'docs/使用手册.md', 'docs/维护与测试.md',
             'docs/new/最终演示架构与任务.md', 'docs/new/任务一_RPE离线渲染实施与验收.md',
             'docs/new/任务二_实时音频引擎部署与测试.md']}
    paths.add(ROOT / 'docs/new/P2线路输入持久化.md')
    paths.add(ROOT / 'docs/new/P2_P4左右映射校正.md')
    paths.add(ROOT / 'docs/new/单声源运动_实现与板端Qt验收.md')
    paths.add(ROOT / 'docs/new/Qt低内存启动与OOM修复.md')
    paths.add(ROOT / 'docs/new/偏心圆周_实现与部署.md')
    paths.add(ROOT / 'docs/new/固定三维圆周_实现与部署.md')
    paths.add(ROOT / 'tools/deploy/run-gui-vnc.sh')
    for name in ['VNC_BRIDGE.md', 'start-vnc.cmd', 'start-vnc.ps1', 'vnc-qt597-bridge.py', 'fonts.conf']:
        paths.add(ROOT / 'tools/deploy' / name)
    paths.add(ROOT / 'docs/new/控制台合并与交互说明.md')
    paths.add(ROOT / 'docs/new/C674x_Q15_FIR集成与部署.md')
    paths.add(ROOT / 'docs/new/距离与房间感模拟_实现与验收.md')
    suffixes = {'.c', '.h', '.inc', '.cfg', '.bld', '.py', '.sh', '.m', '.md',
                '.cpp', '.pro', '.qss', '.qrc', '.xpm'}
    bases = ['host', 'dsp', 'shared', 'tools/rpe', 'tests/rpe', 'tests/spatial']
    if not rpe_only:
        bases.append('frontend_arm')
    for base in bases:
        for path in (ROOT / base).rglob('*'):
            relative = path.relative_to(ROOT)
            if any(p in {'build', 'bin', 'configuro', '__pycache__', 'build-verification'} or
                   p.startswith('build-') for p in relative.parts):
                continue
            if path.name == 'AGENTS.md':
                continue
            if path.is_file() and (path.suffix in suffixes or path.name in ['makefile', 'Makefile', '.gitignore']):
                paths.add(path)
    paths.add(ROOT / 'tests/spatial/input.wav')
    if not rpe_only:
        paths.add(ROOT / 'tests/spatial/output_40e045.wav')
    for base in ['assets/hrir/mit_kemar', 'assets/hrir/ku100', 'assets/hrir/original']:
        paths.update((ROOT / base).rglob('*.wav'))
        for meta in ['catalog.txt', 'ATTRIBUTION.md']:
            meta_path = ROOT / base / meta
            if meta_path.is_file():
                paths.add(meta_path)
    out = ROOT / 'delivery' / ('ex04-source-' + tag + '.tar.gz')
    out.parent.mkdir(parents=True, exist_ok=True)
    if out.exists(): raise ValueError('archive already exists; choose a new tag')
    payload = []
    for path in sorted(paths):
        if not path.is_file(): raise ValueError('missing package input: ' + str(path))
        data = path.read_bytes()
        if path.suffix == '.sh': data = data.replace(b'\r\n', b'\n')
        payload.append((path.relative_to(ROOT).as_posix(), data, path.suffix == '.sh'))
    manifest = ''.join(hashlib.sha256(data).hexdigest() + '  ' + name + '\n' for name, data, _ in payload).encode('utf-8')
    payload.append(('SOURCE_SHA256SUMS', manifest, False))
    with tarfile.open(out, 'w:gz', format=tarfile.PAX_FORMAT) as archive:
        for name, data, executable in payload:
            info = tarfile.TarInfo(name); info.size = len(data); info.mode = 0o755 if executable else 0o644
            archive.addfile(info, io.BytesIO(data))
    data = out.read_bytes()
    for algorithm, suffix in [('sha256', '.sha256'), ('md5', '.md5')]:
        line = hashlib.new(algorithm, data).hexdigest() + '  ' + out.name + '\n'
        Path(str(out) + suffix).write_bytes(line.encode('ascii'))
    print('SOURCE_TAG=' + tag)
    print('ARCHIVE=' + str(out))
    print('FILES=' + str(len(payload)) + ' BYTES=' + str(len(data)))
    return out

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--tag', required=True)
    p.add_argument('--rpe-only', action='store_true', help='omit Qt sources and the historical listening output')
    a = p.parse_args()
    try: package(a.tag, rpe_only=a.rpe_only)
    except (OSError, ValueError) as error: p.exit(1, str(error) + '\n')
if __name__ == '__main__': main()
