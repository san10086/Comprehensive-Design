#!/usr/bin/env python3
"""Install a verified RPE release without deleting unrelated installed files."""
import argparse
import hashlib
from pathlib import Path, PurePosixPath
import shutil

def install(source, destination):
    source, destination = source.resolve(), destination.resolve()
    if source == destination or source in destination.parents or destination in source.parents:
        raise ValueError('source and destination must be separate directories')
    files = []
    for line in (source / 'SHA256SUMS').read_text(encoding='utf-8').splitlines():
        digest, name = line.split('  ', 1)
        path = PurePosixPath(name)
        if path.is_absolute() or '..' in path.parts or '\\' in name:
            raise ValueError('unsafe manifest path: ' + name)
        original = source / name
        if source not in original.resolve().parents or not original.is_file():
            raise ValueError('missing/unsafe release file: ' + name)
        if hashlib.sha256(original.read_bytes()).hexdigest() != digest:
            raise ValueError('release checksum mismatch: ' + name)
        files.append((name, digest))
    if not files or not (source / 'MD5SUMS').is_file():
        raise ValueError('incomplete release manifests')
    for name, _ in files:
        target = destination / name
        if destination not in target.resolve().parents:
            raise ValueError('destination escapes through a symlink: ' + name)
    for name in ['SHA256SUMS', 'MD5SUMS']:
        if destination not in (destination / name).resolve().parents:
            raise ValueError('unsafe destination manifest: ' + name)
    destination.mkdir(parents=True, exist_ok=True)
    for name, _ in files:
        target = destination / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source / name, target)
    for name in ['SHA256SUMS', 'MD5SUMS']:
        target = destination / name
        if destination not in target.resolve().parents:
            raise ValueError('unsafe destination manifest: ' + name)
        shutil.copy2(source / name, target)
    for name, digest in files:
        if hashlib.sha256((destination / name).read_bytes()).hexdigest() != digest:
            raise ValueError('installed checksum mismatch: ' + name)
    print('RPE_INSTALL_OK=' + str(destination))

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source', type=Path, required=True)
    p.add_argument('--destination', type=Path, required=True)
    a = p.parse_args()
    try: install(a.source, a.destination)
    except (OSError, ValueError) as error: p.exit(1, str(error) + '\n')
if __name__ == '__main__': main()
