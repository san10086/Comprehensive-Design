#!/usr/bin/env python3
"""Stage matching ARM/DSP binaries, runtime HRIR and board scripts, with hashes."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
ROOT = Path(__file__).resolve().parents[2]

def validate_fir(symbols, manifest, assembly):
    if manifest.get('spatial_kernel') != 'EX04_Q15_FIR_C674X_V1':
        raise ValueError('source manifest does not identify the Q15 FIR kernel')
    source = 'dsp/dsp_spatial.c'
    if manifest.get('sha256', {}).get(source) != hashlib.sha256((ROOT/source).read_bytes()).hexdigest():
        raise ValueError('DSP spatial source differs from the isolated build manifest')
    for symbol in ['dsp_spatial_process_inplace', 'dsp_spatial_process_dual_directions_inplace']:
        if symbol not in symbols: raise ValueError('DSP map lacks Q15 FIR entry: '+symbol)
    if any(s in symbols for s in ['kSpatialFftTwiddle', 'spatial_fft']):
        raise ValueError('DSP map still contains FFT implementation')
    if assembly is None or not assembly.is_file():
        raise ValueError('pass --fir-assembly from the actual release dsp_spatial object')
    code = '\n'.join(line.partition(';')[0] for line in assembly.read_text(errors='replace').splitlines())
    opcode = re.compile(r'^\s*(?:[A-Za-z_$][\w$]*:\s*)?(?:\|\|\s*)?(?:\[[^\]]+\]\s*)?MPY2(?=\s|[.])', re.I)
    if 'dsp_spatial_process_inplace' not in code or not any(opcode.search(line) for line in code.splitlines()):
        raise ValueError('release assembly does not prove native MPY2 FIR instructions')
def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--app', type=Path, required=True)
    p.add_argument('--firmware', type=Path, required=True)
    p.add_argument('--dsp-map', type=Path, required=True)
    p.add_argument('--manifest', type=Path, required=True,
                   help='ex04-source-manifest.json from the isolated build')
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--fir-assembly', type=Path, help='retained assembly of the release dsp_spatial object')
    p.add_argument('--fixtures', action='store_true', help='include deterministic acceptance inputs and references')
    a = p.parse_args()
    for path in [a.app, a.firmware, a.manifest, a.dsp_map]:
        if not path.is_file(): p.error('missing input: ' + str(path))
    symbols = a.dsp_map.read_text(encoding='utf-8', errors='replace')
    for symbol in ['rpe_spatial_process', 'rpe_spatial_configure', 'SPHDEC1COPY_TI_ISPHDEC1COPY']:
        if symbol not in symbols: p.error('DSP map lacks EX04 codec symbol: ' + symbol)
    if 'kHrirCoefficients' in symbols: p.error('DSP map still embeds the legacy HRIR library')
    # Catch accidental staging of Windows mocks and unrelated host binaries.
    for path, machine in [(a.app, 40), (a.firmware, 140)]:
        data = path.read_bytes()[:20]
        if len(data) < 20 or data[:4] != b'\x7fELF' or data[4:6] != b'\x01\x01' or int.from_bytes(data[18:20], 'little') != machine:
            p.error('expected little-endian ELF32 ARM/C6000 binary: ' + str(path))
    try:
        manifest = json.loads(a.manifest.read_text())
        validate_fir(symbols, manifest, a.fir_assembly)
        validate_room(symbols, manifest)
        validate_capture(manifest, a.app)
    except (OSError, ValueError) as error:
        p.error(str(error))
    if a.output.exists(): p.error('output already exists; choose a fresh directory')
    a.output.mkdir(parents=True)
    shutil.copy2(a.app, a.output / 'app_host_rpe')
    shutil.copy2(a.firmware, a.output / 'dm81xx_c6xdsp_release.xe674')
    shutil.copy2(a.manifest, a.output / 'source-manifest.json')
    shutil.copy2(a.dsp_map, a.output / 'dsp.map')
    shutil.copy2(a.fir_assembly, a.output / 'dsp_spatial.se674')
    shutil.copy2(ROOT / 'host/engine/PROTOCOL.md', a.output / 'ENGINE_PROTOCOL.md')
    shutil.copy2(ROOT / 'host/engine/CAPTURE_MAPPING.md', a.output / 'CAPTURE_MAPPING.md')
    shutil.copy2(ROOT / 'host/engine/MOTION_PROTOCOL.md', a.output / 'MOTION_PROTOCOL.md')
    shutil.copy2(ROOT / 'host/engine/ROOM_PROTOCOL.md', a.output / 'ROOM_PROTOCOL.md')
    hrir_out = a.output / 'hrir'
    hrir_out.mkdir()
    for hrir_set in sorted((ROOT / 'assets/hrir').iterdir()):
        if hrir_set.is_dir() and hrir_set.name != 'original':
            shutil.copytree(hrir_set, hrir_out / hrir_set.name)
    for name in ['run-rpe.sh', 'board-acceptance.sh', 'board-room-acceptance.sh', 'checksums.sh', 'audio-input-p2.sh', 'audio-output-p4.sh']:
        target = a.output / name
        target.write_bytes((ROOT / 'tools/rpe' / name).read_text(encoding='utf-8-sig').encode('utf-8'))
        target.chmod(0o755)
    (a.output / 'app_host_rpe').chmod(0o755)
    if a.fixtures:
        from verify_offline import fixtures
        fixtures(ROOT / 'assets/hrir/mit_kemar', a.output / 'fixtures')
        from room_acceptance import fixtures as room_fixtures
        room_fixtures(ROOT / 'assets/hrir/mit_kemar', a.output / 'room-fixtures')
    files = [path for path in sorted(a.output.rglob('*')) if path.is_file()]
    for algorithm, filename in [('sha256', 'SHA256SUMS'), ('md5', 'MD5SUMS')]:
        records = [hashlib.new(algorithm, path.read_bytes()).hexdigest() + '  ' +
                   path.relative_to(a.output).as_posix() for path in files]
        (a.output / filename).write_bytes(('\n'.join(records) + '\n').encode('utf-8'))
    print('Staged:', a.output, 'files:', len(records))
def validate_room(symbols, manifest):
    if manifest.get('room_protocol') != 5 or manifest.get('motion_renderer') != 'EX04_MOTION_3D_FIXED_V1':
        raise ValueError('source manifest must identify protocol v5 and motion renderer')
    for name in ['dsp/dsp_room.c', 'dsp/dsp_room.h', 'shared/RpeSpatialProtocol.h',
                 'dsp/dsp_motion.c','dsp/dsp_motion.h','shared/MotionConfig.h','dsp/rpe/RpeSpatial.c']:
        if manifest.get('sha256',{}).get(name) != hashlib.sha256((ROOT/name).read_bytes()).hexdigest():
            raise ValueError('room source differs from build manifest: '+name)
    for symbol in ['dsp_room_process', 'dsp_room_configure', 'dsp_spatial_process_float',
                   'dsp_motion_generate','dsp_spatial_process_motion_float','rpe_spatial_motion_bank']:
        if symbol not in symbols: raise ValueError('DSP map lacks room entry: '+symbol)
    if 'dsp_spatial_process_orbit_inplace' in symbols:
        raise ValueError('DSP map still contains the retired orbit renderer')

def validate_capture(manifest, app):
    if manifest.get('capture_mapping') != 'EX04_CAPTURE_MAP_V1':
        raise ValueError('source manifest must identify capture mapping v1')
    for name in ['host/backend/captureMap.h', 'host/app/main.c', 'host/engine/audioEngine.c']:
        if manifest.get('sha256', {}).get(name) != hashlib.sha256((ROOT/name).read_bytes()).hexdigest():
            raise ValueError('capture source differs from build manifest: '+name)
    if b'EX04_CAPTURE_SWAP' not in app.read_bytes():
        raise ValueError('ARM binary lacks the capture mapping configuration')

if __name__ == '__main__': main()
