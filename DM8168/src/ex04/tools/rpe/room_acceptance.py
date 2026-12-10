#!/usr/bin/env python3
"""Create room references/listening inputs or compare WAVs returned by a board.
Uses the independent double-precision model; no native DSP output as reference.
"""
import argparse
from array import array
import hashlib
import json
from datetime import datetime, timezone
import math
from pathlib import Path
import struct
import sys
import wave

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tests/rpe'))
from room_reference import render, quantize, fixture, RATE

CASES=[('dry-near',False,0,10,10),('small-near',False,1,10,10),
       ('small-mid',False,1,40,10),('small-far',False,1,80,10),
       ('hall-near',False,2,10,10),('dual-small',True,1,10,80),
       ('dual-hall',True,2,10,80),('dual-swapped',True,2,80,10)]

def read(path,channels=2):
    with wave.open(str(path),'rb') as w:
        if (w.getnchannels(),w.getsampwidth(),w.getframerate())!=(channels,2,RATE):
            raise ValueError('expected 44.1-kHz PCM16: '+str(path))
        frames=w.getnframes(); raw=w.readframes(frames)
        if len(raw)!=frames*channels*2: raise ValueError('truncated WAV: '+str(path))
    return struct.unpack('<%dh'%(len(raw)//2),raw)

def write(path,pcm):
    values=array('h',pcm)
    if sys.byteorder!='little': values.byteswap()
    with wave.open(str(path),'wb') as w:
        w.setparams((2,2,RATE,0,'NONE','')); w.writeframes(values.tobytes())

def fixtures(hrir,output):
    if output.exists(): raise ValueError('choose a fresh fixture directory')
    output.mkdir(parents=True)
    pcm=fixture(); write(output/'numeric.wav',pcm)
    cases=[]; hrir_hashes={}
    for name,dual,preset,a,b in CASES:
        pairs=[]
        for az in ([270,90] if dual else [0]):
            pair=[]
            for ear in 'LR':
                path=hrir/'elev0'/('%s0e%03da.wav'%(ear,az))
                pair.append(read(path,1)); hrir_hashes[path.relative_to(hrir).as_posix()]=hashlib.sha256(path.read_bytes()).hexdigest()
            pairs.append(pair)
        tail=511 if preset==0 else (49021 if preset==1 else 141631)
        values=quantize(render(pcm,pairs,preset,[a,b],len(pcm)//2+tail))
        write(output/(name+'-reference.wav'),values)
        cases.append(dict(name=name,dual=dual,preset=preset,distance_a=a,distance_b=b,
                          input_frames=len(pcm)//2,max_tail_frames=tail,tolerance_lsb=4))
    original=read(ROOT/'tests/spatial/input.wav'); count=len(original)//2
    single=[]; dual=[]
    for n in range(10*RATE):
        local=n%(5*RATE); at=local%count
        # Fixed gain and 10-ms edge fades. B is an independently identifiable
        # gated musical tone; the single input is identical L/R for clarity.
        edge=min(1.,local/441.,(5*RATE-1-local)/441.)
        a=int(.5*edge*(original[2*at]+original[2*at+1])/2)
        envelope=max(0.,math.sin(math.pi*(n%RATE)/RATE))**4
        b=int(7000*edge*envelope*math.sin(2*math.pi*523.25*n/RATE))
        single.extend([a,a]); dual.extend([a,b])
    write(output/'listen-single.wav',single); write(output/'listen-dual.wav',dual)
    manifest=dict(reference='independent double precision',rate=RATE,cases=cases,hrir_sha256=hrir_hashes)
    manifest['input_sha256']=hashlib.sha256((output/'numeric.wav').read_bytes()).hexdigest()
    (output/'room-cases.json').write_text(json.dumps(manifest,indent=2)+'\n',encoding='utf-8')
    print('ROOM_FIXTURES='+str(output))

def compare(fixtures_dir,results,report):
    manifest=json.loads((fixtures_dir/'room-cases.json').read_text())
    rows=[]
    for case in manifest['cases']:
        name=case['name']; row=dict(case=name,passed=False)
        try:
            expected=read(fixtures_dir/(name+'-reference.wav')); actual=read(results/(name+'.wav'))
            frames=len(actual)//2; body=case['input_frames']; limit=len(expected)//2
            if case['preset']==0:
                if frames!=body+511: raise ValueError('dry FIR tail length mismatch')
            elif frames<body+8820 or frames>limit or any(abs(v)>1 for v in actual[-17640:]):
                raise ValueError('incomplete/invalid room tail')
            if any(abs(v)>1 for v in expected[len(actual):]): raise ValueError('render truncated an audible reference tail')
            error=max((abs(x-y) for x,y in zip(actual,expected)),default=0)
            row.update(frames=frames,max_error_lsb=error,tolerance_lsb=case['tolerance_lsb'],
                       sha256=hashlib.sha256((results/(name+'.wav')).read_bytes()).hexdigest(),
                       passed=error<=case['tolerance_lsb'])
        except (OSError,ValueError,wave.Error) as e: row['error']=str(e)
        row.update(configuration={key:case[key] for key in ('dual','preset','distance_a','distance_b')},
                   output=name+'.wav',reference='independent-room-double-v1',
                   verified_at=datetime.now(timezone.utc).isoformat())
        rows.append(row); print(json.dumps(row))
    report.write_text(json.dumps(dict(board_listening='pending',cases=rows),indent=2)+'\n',encoding='utf-8')
    return all(r['passed'] for r in rows)

def main():
    p=argparse.ArgumentParser(description=__doc__); sub=p.add_subparsers(dest='command',required=True)
    f=sub.add_parser('fixtures'); f.add_argument('--hrir',type=Path,default=ROOT/'assets/hrir/mit_kemar'); f.add_argument('--output',type=Path,required=True)
    c=sub.add_parser('compare'); c.add_argument('--fixtures',type=Path,required=True); c.add_argument('--results',type=Path,required=True); c.add_argument('--report',type=Path,required=True)
    a=p.parse_args()
    if a.command=='fixtures': fixtures(a.hrir,a.output)
    elif not compare(a.fixtures,a.results,a.report): raise SystemExit(1)
if __name__=='__main__': main()
