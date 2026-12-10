#!/usr/bin/env python3
"""Generate deterministic direct-Q15 fixtures and compare returned board WAVs.

No third-party modules. Thresholds apply to these fixtures, not arbitrary audio.
"""
import argparse
from array import array
import hashlib
import json
from datetime import datetime, timezone
from pathlib import Path
import struct
import sys
import wave

CASES = [('single40', 'spatial40', (40, 45), None, 0),
         ('single60', 'spatial60', (60, 250), None, 0),
         ('dual', 'dual4060', (60, 250), (40, 45), 0),
         ('generic', 'spatial', (-40, 45), None, 0),
         ('generic-dual', 'dual', (-40, 45), (90, 0), 0)]
def f32(v): return struct.unpack('<f', struct.pack('<f', v))[0]
def trunc(v, divisor): return v // divisor if v >= 0 else -((-v) // divisor)
def saturate(v): return min(32767, max(-32768, v))
def round_pcm(v): return saturate(int(v + 0.5) if v >= 0 else -int(-v + 0.5))
def q15(v): return saturate((v + 16384) >> 15 if v >= 0 else -((-v + 16384) >> 15))
def read_wav(path, channels=None, frames=None):
    with wave.open(str(path), 'rb') as w:
        if (w.getframerate(), w.getsampwidth(), w.getcomptype()) != (44100, 2, 'NONE'):
            raise ValueError('requires 44100-Hz PCM16: ' + str(path))
        if channels is not None and w.getnchannels() != channels: raise ValueError('channels: ' + str(path))
        if frames is not None and w.getnframes() != frames: raise ValueError('frames: ' + str(path))
        count, ch = w.getnframes(), w.getnchannels()
        raw = w.readframes(count)
        if len(raw) != count * ch * 2: raise ValueError('truncated: ' + str(path))
    data = array('h'); data.frombytes(raw)
    if sys.byteorder != 'little': data.byteswap()
    return ch, count, data

def write_wav(path, data):
    values = array('h', data)
    if sys.byteorder != 'little': values.byteswap()
    with wave.open(str(path), 'wb') as w:
        w.setparams((2, 2, 44100, 0, 'NONE', 'not compressed')); w.writeframes(values.tobytes())
def pair(root, direction):
    e, a = direction
    return [read_wav(root / ('elev%d' % e) / ('%s%de%03da.wav' % (ear, e, a)), 1, 512)[2]
            for ear in ['L', 'R']]
def fir(source, coefficients, raw=False):
    out = []
    n = len(source)
    for i in range(n + 511):
        total = 0
        for k in range(max(0, i-n+1), min(511, i)+1):
            total += source[i-k] * coefficients[k]
        out.append(total if raw else q15(total))
    return out

def fixtures(root, output):
    output.mkdir(parents=True, exist_ok=True)
    n, rng, stereo = 4097, 0x31415926, []
    for _ in range(2*n):
        rng = (rng*1664525 + 1013904223) & 0xffffffff
        value = rng >> 16
        stereo.append(value if value < 32768 else value-65536)
    write_wav(output / 'input.wav', stereo)
    low = [trunc(v, 8) for v in stereo]
    write_wav(output / 'dual-input.wav', low)
    mono = [trunc(stereo[2*i]+stereo[2*i+1], 2) for i in range(n)]
    for name, mode, a, b, tolerance in CASES:
        h = pair(root, a)
        if b:
            h2 = pair(root, b)
            ears_a = [fir(low[0::2], h[ear], raw=True) for ear in range(2)]
            ears_b = [fir(low[1::2], h2[ear], raw=True) for ear in range(2)]
            # Mix unrounded Q30 sums with equal weights, then quantize once.
            expected = [saturate(trunc(v+32768 if v >= 0 else v-32768, 65536))
                        for i in range(n+511) for ear in range(2)
                        for v in [ears_a[ear][i]+ears_b[ear][i]]]
        else:
            ears = [fir(mono, h[ear]) for ear in range(2)]
            expected = [ears[ear][i] for i in range(n+511) for ear in range(2)]
        write_wav(output / (name+'-reference.wav'), expected)
    manifest = {p.name: hashlib.sha256(p.read_bytes()).hexdigest()
                for p in output.glob('*.wav')}
    (output / 'fixture-sha256.json').write_text(json.dumps(manifest, indent=2)+'\n')
    print('Fixtures:', n, 'input frames; expected output:', n+511, 'frames')

def compare(fixtures_dir, results, report):
    records, passed = [], True
    for name, mode, a, b, tolerance in CASES:
        try:
            _, count, expected = read_wav(fixtures_dir / (name+'-reference.wav'), 2)
            actual_path = results / (name+'.wav')
            _, _, actual = read_wav(actual_path, 2, count)
            errors = [abs(x-y) for x,y in zip(actual, expected)]
            body = max(errors[:4097*2], default=0)
            tail = max(errors[4097*2:], default=0)
            ok = max(body, tail) <= tolerance
            record = dict(case=name, frames=count, body_max_lsb=body, tail_max_lsb=tail,
                          tolerance=tolerance, passed=ok,
                          sha256=hashlib.sha256(actual_path.read_bytes()).hexdigest())
        except (OSError, ValueError, wave.Error, EOFError) as error:
            ok = False; record = dict(case=name, passed=False, error=str(error))
        passed &= ok; records.append(record); print(json.dumps(record))
        record.update(configuration=dict(mode=mode,source_a=a,source_b=b),
                      output=name+'.wav',reference='direct-q15-v1',
                      verified_at=datetime.now(timezone.utc).isoformat())
    if report:
        report.write_text(json.dumps({'passed': passed, 'cases': records}, indent=2)+'\n')
    return passed

def main():
    p = argparse.ArgumentParser(description=__doc__); sub = p.add_subparsers(dest='command', required=True)
    f = sub.add_parser('fixtures'); f.add_argument('--hrir', type=Path, required=True); f.add_argument('--output', type=Path, required=True)
    c = sub.add_parser('compare'); c.add_argument('--fixtures', type=Path, required=True); c.add_argument('--results', type=Path, required=True); c.add_argument('--report', type=Path)
    a = p.parse_args()
    if a.command == 'fixtures': fixtures(a.hrir, a.output)
    else: return 0 if compare(a.fixtures, a.results, a.report) else 1
    return 0
if __name__ == '__main__': sys.exit(main())
