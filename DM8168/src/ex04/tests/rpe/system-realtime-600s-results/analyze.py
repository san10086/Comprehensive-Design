"""Recompute whole-system checks from engine logs and status snapshots."""
import csv
import json
import math
import re
import sys
from pathlib import Path


def analyze(folder):
    text = (folder / 'engine.log').read_text()
    final, = re.findall(r'^ENGINE_FINAL (.+)$', text, re.M)
    e = json.loads(final)
    times = [int(x) for x in re.findall(r'^DSP_TIME,1024,([0-9]+)$', text, re.M)]
    snaps = [json.loads(x) for x in (folder / 'status.jsonl').read_text().splitlines() if x.strip()]
    n = len(times)
    if not n or n != text.count('DSP_TIME,') or any(t < 2 or t > 65534 or t % 2 for t in times):
        raise ValueError('Invalid DSP timing records')
    keys = 'captured processed played dropped capture_xruns playback_xruns over_budget service_over_budget history_resets clipped_samples'.split()
    row = {k: e[k] for k in keys}
    row.update(session=e['session'], snapshots=len(snaps),
               audio_s=round(e['capture_frames']/44100, 6), elapsed_s=e['elapsed_us']/1e6,
               dsp_mean_ms=round(sum(times)/n/1000, 6),
               dsp_p95_ms=sorted(times)[math.ceil(.95*n)-1]/1000,
               dsp_max_ms=max(times)/1000, dsp_late=sum(t*44100 > 1024*1000000 for t in times))
    ok = (e['ok'] and e['mode'] == 6 and e['event'] == 'finished' and e['state'] == 'stopped'
          and re.search(r'^RPE configured: version=5 mode=6 A=46845 .*pairs=1 .*tail=511', text, re.M)
          and 'ENGINE_START session='+e['session']+' ' in text and 'rate=44100 frames=1024' in text
          and n == 25840 == e['captured'] == e['processed'] == e['played']
          and e['capture_frames'] == e['playback_frames'] == n*1024 and e['elapsed_us'] >= 600000000
          and not any(e[k] for k in keys[3:9]) and not row['dsp_late']
          and all(s['session'] == e['session'] and s['mode'] == 6 and s['event'] == 'status' and s['ok'] for s in snaps))
    if len(snaps) != 23:
        print('Warning: expected 23 status snapshots', file=sys.stderr)
    row['result'] = 'PASS' if ok else 'FAIL'
    return row


if __name__ == '__main__':
    root = Path(__file__).resolve().parent / 'results'
    paths = [Path(p) for p in sys.argv[1:]] or [root]
    rows = [analyze(p) for p in paths]
    writer = csv.DictWriter(sys.stdout, fieldnames=['result'] + sorted(set(rows[0])-{'result'}), lineterminator='\n')
    writer.writeheader()
    writer.writerows(rows)
    if any(r['result'] != 'PASS' for r in rows):
        sys.exit(1)
