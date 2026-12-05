#!/usr/bin/env python3
"""Combine freshly built RPE and Qt outputs from this verified source tree."""
import hashlib
import json
from pathlib import Path, PurePosixPath
import shutil
import tarfile

ROOT = Path(__file__).resolve().parents[2]


def digest(path, algorithm='sha256'):
    return hashlib.new(algorithm, path.read_bytes()).hexdigest()


def verify(root, manifest):
    records = {}
    for line in (root / manifest).read_text(encoding='utf-8').splitlines():
        expected, name = line.split('  ', 1)
        path = PurePosixPath(name)
        if path.is_absolute() or '..' in path.parts or '\\' in name or name in records:
            raise ValueError('unsafe/duplicate manifest entry: ' + name)
        target = root / name
        if root.resolve() not in target.resolve().parents or digest(target) != expected:
            raise ValueError('missing/changed source or output: ' + name)
        records[name] = expected
    if not records:
        raise ValueError('empty manifest')
    return records


def main():
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--backend', type=Path, required=True)
    parser.add_argument('--qt-build', type=Path, required=True)
    parser.add_argument('--qt-test', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    source = verify(ROOT, 'SOURCE_SHA256SUMS')
    backend = args.backend.resolve()
    verify(backend, 'SHA256SUMS')
    provenance = json.loads((backend / 'source-manifest.json').read_text())
    if provenance.get('spatial_kernel') != 'EX04_Q15_FIR_C674X_V1':
        raise ValueError('expected newly built Q15 FIR backend')
    for name, expected in provenance['sha256'].items():
        if source.get(name) != expected:
            raise ValueError('backend differs from the source package: ' + name)
    replacements = {
        'ex04_frontend_arm': args.qt_build / 'bin/ex04_frontend_arm',
        'ex04_ipc_peer': args.qt_build / 'bin/ex04_ipc_peer',
        'diagnostics/test_engine_client': args.qt_test,
    }
    for name, path in replacements.items():
        header = path.read_bytes()[:20]
        if header[:6] != b'\x7fELF\x01\x01' or int.from_bytes(header[18:20], 'little') != 40:
            raise ValueError('expected ELF32 ARM: ' + str(path))
    for name in ['run-qt4.sh', 'run-qt5.sh']:
        replacements[name] = ROOT / 'frontend_arm' / name
    if b'EX04_POSIX_SPAWN_V1' not in replacements['ex04_frontend_arm'].read_bytes():
        raise ValueError('Qt executable lacks the Linux low-memory audio launcher')
    output = args.output.resolve()
    runtime = Path(str(output) + '.tar.gz')
    if output.exists() or any(Path(str(runtime) + suffix).exists() for suffix in ['', '.sha256', '.md5']):
        raise ValueError('choose a fresh output path')
    if backend == output or backend in output.parents or output in backend.parents:
        raise ValueError('backend and output must be separate directories')
    shutil.copytree(backend, output)
    for name, path in replacements.items():
        target = output / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, target)
        target.chmod(0o755)
    shutil.copy2(ROOT / 'SOURCE_SHA256SUMS', output / 'SOURCE_PACKAGE_SHA256SUMS')
    info = {
        'source_manifest_sha256': digest(ROOT / 'SOURCE_SHA256SUMS'),
        'qt_version': '5.9.7 (checked by build_full.sh)',
        'frontend_source_sha256': {n: h for n, h in source.items() if n.startswith('frontend_arm/')},
        'binaries_sha256': {n: digest(output / n) for n in replacements},
        'board_acceptance': 'pending',
        'p2_initialization': 'system alsa-state; no automatic mixer initialization',
        'capture_mapping': provenance.get('capture_mapping'),
        'motion_renderer': provenance.get('motion_renderer'),
        'room_protocol': provenance.get('room_protocol'),
        'audio_process_launcher': 'EX04_POSIX_SPAWN_V1',
        'local_spawn_tests': 'not run; actual SDK and board OOM verification pending',
        'local_motion_tests': 'see packaged fixed-3D validation record; target acceptance pending',
        'capture_swap_default_dm8168': 1,
    }
    (output / 'FULL_BUILD_INFO.json').write_text(json.dumps(info, indent=2) + '\n', encoding='utf-8')
    files = sorted(p for p in output.rglob('*') if p.is_file() and p.name not in ['SHA256SUMS', 'MD5SUMS'])
    for algorithm, name in [('sha256', 'SHA256SUMS'), ('md5', 'MD5SUMS')]:
        (output / name).write_bytes(''.join(digest(p, algorithm) + '  ' + p.relative_to(output).as_posix() + '\n' for p in files).encode('utf-8'))
    verify(output, 'SHA256SUMS')
    with tarfile.open(runtime, 'x:gz') as archive:
        archive.add(output, arcname='.')
    for algorithm, suffix in [('sha256', '.sha256'), ('md5', '.md5')]:
        Path(str(runtime) + suffix).write_bytes((digest(runtime, algorithm) + '  ' + runtime.name + '\n').encode('ascii'))
    print('FULL_RELEASE_OK=' + str(output))
    print('RUNTIME_PACKAGE=' + str(runtime))


if __name__ == '__main__':
    main()
