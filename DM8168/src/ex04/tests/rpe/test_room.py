#!/usr/bin/env python3
"""Production DSP/codec/CLI versus an independent scalar acoustic reference.
Results are local numerical evidence, not board performance or listening proof.
"""
import json
import importlib.util
import math
import os
from pathlib import Path
import struct
import subprocess
import unittest
import wave
from build_tests import build, BUILD, ROOT
from room_reference import render, quantize, fixture, RATE

def read_pcm(path):
    with wave.open(str(path),'rb') as w:
        assert (w.getnchannels(),w.getsampwidth(),w.getframerate()) == (2,2,RATE)
        raw=w.readframes(w.getnframes())
    return list(struct.unpack('<%dh'%(len(raw)//2),raw))

def write_pcm(path,pcm):
    with wave.open(str(path),'wb') as w:
        w.setparams((2,2,RATE,0,'NONE',''))
        w.writeframes(struct.pack('<%dh'%len(pcm),*pcm))

def t20(pcm):
    # Independent low-frequency measurement: 250-Hz one-pole and Schroeder EDC.
    filtered=[]; low=0.; pole=math.exp(-2*math.pi*250/RATE)
    for i in range(0,len(pcm),2):
        low=(1-pole)*(.5*(pcm[i]+pcm[i+1]))+pole*low
        filtered.append(low*low)
    energy=0.
    for i in range(len(filtered)-1,-1,-1):
        energy+=filtered[i]; filtered[i]=energy
    start=int(.12*RATE); e0=filtered[start]
    points=[(i/RATE,10*math.log10(e/e0)) for i,e in enumerate(filtered)
            if i>=start and e>=e0*.001 and -25 <= 10*math.log10(e/e0) <= -5]
    count=len(points); assert count>100
    sx=sum(x for x,y in points); sy=sum(y for x,y in points)
    slope=(sum(x*y for x,y in points)-sx*sy/count)/(sum(x*x for x,y in points)-sx*sx/count)
    return -60/slope

class RoomTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app=build(); cls.dir=BUILD/'room-results'; cls.dir.mkdir(exist_ok=True)
        cls.probeBinary=BUILD/('room_test.exe' if os.name=='nt' else 'room_test')
        subprocess.run([os.environ.get('CC','gcc'),'-std=c99','-O2','-Wall','-Wextra','-Werror',
            '-DEX04_EXTERNAL_HRIR',*[str(ROOT/s) for s in ['tests/rpe/room_test.c',
            'dsp/rpe/RpeSpatial.c','dsp/dsp_spatial.c','dsp/dsp_room.c', 'dsp/dsp_motion.c']],'-lm','-o',str(cls.probeBinary)],check=True)
        cls.report=[]
    @classmethod
    def tearDownClass(cls):
        (cls.dir/'numerical-report.json').write_text(json.dumps(cls.report,indent=2)+'\n')
    def probe(self,dual,preset,a,b,frames,chunk=1024):
        path=self.dir/('raw-%s-%s-%s-%s-%s.pcm'%(dual,preset,a,b,chunk))
        subprocess.run([str(self.probeBinary),str(path),str(dual),str(preset),str(a),str(b),
                        str(frames),str(chunk)],check=True,timeout=30)
        raw=path.read_bytes(); return list(struct.unpack('<%dh'%(len(raw)//2),raw))
    def run_file(self,preset='small',dual=False,a='1.0',b='1.0',pcm=None,name='cli'):
        src=self.dir/(name+'-input.wav'); out=self.dir/(name+'.wav')
        write_pcm(src,fixture() if pcm is None else pcm)
        args=[str(self.app),'file','--input',str(src),'--output',str(out),'--algo','room-dual' if dual else 'room',
              '--room',preset]
        if dual: args+=['--a-elevation','0','--a-azimuth','270','--b-elevation','0','--b-azimuth','90',
                       '--a-distance',a,'--b-distance',b]
        else: args+=['--elevation','0','--azimuth','0','--distance',a]
        result=subprocess.run(args,env=dict(os.environ,EX04_HRIR_ROOT=str(ROOT/'assets/hrir/mit_kemar')),
                              capture_output=True,text=True,timeout=30)
        (self.dir/(name+'.log')).write_text(result.stdout+result.stderr)
        self.assertEqual(result.returncode,0,result.stdout+result.stderr)
        return read_pcm(out)
    def test_core_state_transition_validation_and_headroom(self):
        p=subprocess.run([str(self.probeBinary)],capture_output=True,text=True)
        self.assertEqual(p.returncode,0,p.stdout+p.stderr)
        print(p.stdout.strip())
        self.assertIn('ROOM core PASS',p.stdout)
    def test_independent_reference_and_partitions(self):
        cases=[(0,0,10,10),(0,0,80,10),(0,1,10,10),(0,1,80,10),(0,2,40,10),
               (1,2,10,80),(1,1,25,63)]
        for dual,preset,a,b in cases:
            frames=317+(511 if preset==0 else (141631 if preset==2 else 49021))
            actual=self.probe(dual,preset,a,b,frames)
            ref=quantize(render(fixture(),[[[32767],[32767]]]*(2 if dual else 1),preset,[a,b],frames))
            maximum=max(abs(x-y) for x,y in zip(actual,ref))
            self.report.append(dict(dual=bool(dual),preset=preset,distance_a=a,distance_b=b,
                                    frames=frames,max_error_lsb=maximum,tolerance_lsb=4))
            self.assertLessEqual(maximum,4)
            if preset==1:
                self.assertEqual(actual,self.probe(dual,preset,a,b,frames,137))
    def test_distance_energy_drr_and_room_decay(self):
        energy=[]; drr=[]
        for a in [10,40,80]:
            pcm=self.probe(0,1,a,10,49021)
            dry=sum(v*v for v in pcm[:2*300])
            wet=sum(v*v for v in pcm[2*600:])
            energy.append(dry); drr.append(dry/wet)
        self.assertTrue(energy[0]>energy[1]>energy[2]); self.assertTrue(drr[0]>drr[1]>drr[2])
        decay={}
        for preset,target in [(1,.45),(2,1.5)]:
            pcm=self.probe(0,preset,10,10,150000)
            value=t20(pcm); decay[preset]=value
            self.report.append(dict(measurement='low_frequency_t20',preset=preset,rt60_seconds=value,target=target))
            self.assertLessEqual(abs(value-target)/target,.20)
        self.assertGreater(decay[2],decay[1]*2)
    def test_cli_runtime_hrir_full_tail_and_reference(self):
        for preset,dual,a,b in [('dry',False,'4.0','1.0'),('small',False,'1.0','1.0'),('hall',True,'1.0','8.0')]:
            pcm=self.run_file(preset,dual,a,b,name='cli-'+preset)
            pairs=[]
            for e,az in ([(0,270),(0,90)] if dual else [(0,0)]):
                pair=[]
                for ear in 'LR':
                    path=ROOT/'assets/hrir/mit_kemar'/('elev%d'%e)/('%s%de%03da.wav'%(ear,e,az))
                    with wave.open(str(path),'rb') as w: pair.append(struct.unpack('<512h',w.readframes(512)))
                pairs.append(pair)
            reference=quantize(render(fixture(),pairs,['dry','small','hall'].index(preset),
                                      [round(float(a)*10),round(float(b)*10)],len(pcm)//2))
            maximum=max(abs(x-y) for x,y in zip(pcm,reference)); self.assertLessEqual(maximum,4)
            self.report.append(dict(case='runtime-hrir-'+preset,frames=len(pcm)//2,max_error_lsb=maximum))
            if preset=='dry': self.assertEqual(len(pcm)//2,317+511)
            else:
                self.assertGreaterEqual(len(pcm)//2,317+8820)
                self.assertTrue(all(abs(v)<=1 for v in pcm[-8820*2:]))
    def test_cli_edges_and_bad_parameters(self):
        for n in [1,17,511,1025]:
            result=self.run_file('small',pcm=([0,0]*n),name='silence-'+str(n))
            self.assertTrue(all(v==0 for v in result))
        for values in [['--distance','0.9'],['--distance','8.1'],['--distance','nan'],
                       ['--distance','1.01'],['--room','unknown'],['--a-distance','2.0']]:
            p=subprocess.run([str(self.app),'file','--input','missing.wav','--algo','room',
                '--elevation','0','--azimuth','0',*values,'--check'],capture_output=True,text=True)
            self.assertNotEqual(p.returncode,0,p.stdout+p.stderr)
    def test_board_comparator_and_negative_controls(self):
        spec=importlib.util.spec_from_file_location('room_acceptance',ROOT/'tools/rpe/room_acceptance.py')
        acceptance=importlib.util.module_from_spec(spec); spec.loader.exec_module(acceptance)
        directory=self.dir/'acceptance-fixtures'
        # This suite preserves evidence; repeated runs must use a fresh BUILD.
        acceptance.fixtures(ROOT/'assets/hrir/mit_kemar',directory)
        for name,dual,preset,a,b in acceptance.CASES:
            self.run_file(['dry','small','hall'][preset],dual,str(a/10),str(b/10),name=name)
        report=self.dir/'board-comparison.json'
        self.assertTrue(acceptance.compare(directory,self.dir,report))
        path=self.dir/'small-near.wav'; pcm=read_pcm(path); original=list(pcm)
        pcm[0]+=100; write_pcm(path,pcm)
        self.assertFalse(acceptance.compare(directory,self.dir,self.dir/'negative-corruption.json'))
        write_pcm(path,original[:-18000])
        self.assertFalse(acceptance.compare(directory,self.dir,self.dir/'negative-tail.json'))
        write_pcm(path,original)

if __name__=='__main__': unittest.main(verbosity=2)
