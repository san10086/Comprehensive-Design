#!/usr/bin/env python3
"""Real engine + RPE + DSP code with platform I/O and TI transport mocked.
No claim about POSIX sockets, ALSA drivers or target ABI is made here.
"""
import json
import os
import subprocess
import tempfile
import unittest
from build_tests import build, BUILD, ROOT

class EngineTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        build()  # generate the same accurate TI headers used by offline tests
        cls.binary = BUILD / ('engine_mock.exe' if os.name == 'nt' else 'engine_mock')
        sources = ['host/app/main.c', 'host/engine/audioEngine.c', 'host/rpe/rpeDsp.c',
                   'host/rpe/hrirLoader.c', 'host/rpe/hrirCatalog.c', 'host/audio/audioWav.c', 'dsp/rpe/sphdec1_copy.c',
                   'dsp/rpe/RpeSpatial.c', 'dsp/dsp_spatial.c', 'dsp/dsp_room.c', 'dsp/dsp_motion.c', 'tests/rpe/mock_transport.c',
                   'tests/rpe/mock_audio.c', 'tests/rpe/mock_engine_io.c']
        subprocess.run([os.environ.get('CC','gcc'), '-std=c99', '-O2', '-Wall', '-Wextra', '-Werror',
                        '-Wformat-truncation=2', '-D_FORTIFY_SOURCE=2', '-DEX04_ENGINE',
                        '-DEX04_USE_RPE', '-DEX04_EXTERNAL_HRIR', '-DPLATFORM_DM8168',
                        '-I'+str(BUILD/'include'), '-I'+str(ROOT),
                        *[str(ROOT/s) for s in sources], '-pthread', '-lm',
                        *(['-lssp'] if os.name=='nt' else []), '-o', str(cls.binary)], check=True)
    def run_engine(self, script, expected=0, timeout_ms=500, startup_timeout_ms=15000, extra=(), **env):
        with tempfile.TemporaryDirectory(dir=BUILD) as directory:
            path = os.path.join(directory,'commands')
            with open(path,'w') as f: f.write(script)
            variables = dict(os.environ, EX04_ENGINE_SCRIPT=path,
                             EX04_CAPTURE_SWAP='0',
                             EX04_HRIR_ROOT=str(ROOT/'assets/hrir/mit_kemar'))
            for key,value in env.items():
                if value is None: variables.pop(key,None)
                else: variables[key]=str(value)
            p = subprocess.run([str(self.binary),'engine','--timeout-ms',str(timeout_ms),
                                '--startup-timeout-ms',str(startup_timeout_ms), *extra], env=variables,
                               capture_output=True, text=True, timeout=8)
        self.assertEqual(p.returncode,expected,p.stdout+p.stderr)
        replies=[json.loads(s[11:]) for s in p.stdout.splitlines() if s.startswith('MOCK_REPLY ')]
        waves=[json.loads(s[10:]) for s in p.stdout.splitlines() if s.startswith('MOCK_WAVE ')]
        finals=[json.loads(s[13:]) for s in p.stdout.splitlines() if s.startswith('ENGINE_FINAL ')]
        if expected!=124:
            self.assertIn('MOCK_CLEANUP_OK',p.stdout)
            self.assertIn('MOCK_IO_CLOSED',p.stdout)
        return p,replies,waves,finals[-1] if finals else None
    def test_full_output_energy_is_independent_of_wave_tap(self):
        _,replies,waves,final=self.run_engine('1 hello\n50 2 watch /tmp/level-tap\n750 3 status\n850 4 stop\n',
            EX04_ENGINE_LEVEL_IMPULSES=1)
        self.assertTrue(waves)
        self.assertTrue(all(all(value==0 for value in row['pcm']) for row in waves))
        self.assertGreater(final['level_frames'],0)
        self.assertGreater(final['level_energy_l'],0)
        self.assertEqual(final['level_energy_r'],4*final['level_energy_l'])
        self.assertGreater(final['processed_frames'],final['level_frames'])
        self.assertLessEqual(final['level_frames'],11025+1023)

    def test_fixed_three_dimensional_control_and_arguments(self):
        script=('1 hello\n'
                '100 2 set-motion 0 4 12000 80 40 15 10 60 180 0 0 0 35\n'
                '200 3 status\n'
                '250 4 set-motion 0 5 12000 20 40 15 10 60 0 1 1 0 0\n'
                '350 5 status\n'
                '400 6 set-motion 0 5 12000 20 40 15 10 60 0 1 0 1 0\n'
                '500 7 set-motion 0 6 12000 20 40 15 10 60 0 1 0 0 0\n'
                '600 8 stop\n')
        p,replies,_,final=self.run_engine(script,timeout_ms=1000)
        events={r['id']:r for r in replies}
        self.assertIn('MOTION_BANK directions=120 bytes=245780',p.stdout)
        self.assertEqual(events[2]['event'],'applied')
        self.assertEqual(events[3]['motion_type'],4)
        self.assertEqual(events[3]['motion_radius'],20)
        self.assertEqual(events[3]['motion_bearing'],0)
        self.assertEqual(events[3]['motion_eccentricity'],0)
        self.assertEqual(events[4]['motion_type'],5)
        self.assertEqual(events[4]['motion_phase'],events[5]['motion_phase'])
        self.assertEqual(events[6]['event'],'applied')
        self.assertFalse(events[7]['ok'])
        self.assertEqual(final['motion_type'],5)
        for name in ['tilted40','front-circle']:
            result=subprocess.run([str(self.binary),'engine','--mode','14','--trajectory',name,'--check'],
                                  capture_output=True,text=True,timeout=3)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)

    def test_fixed_three_dimensional_offline_and_audio(self):
        import wave
        with tempfile.TemporaryDirectory(dir=BUILD) as directory:
            script=os.path.join(directory,'commands')
            with open(script,'w') as commands: commands.write('1 hello\n300 2 stop\n')
            variables=dict(os.environ,EX04_CAPTURE_SWAP='0',EX04_ENGINE_SCRIPT=script,
                           EX04_HRIR_ROOT=str(ROOT/'assets/hrir/mit_kemar'))
            outputs=[]
            for trajectory,name in [(4,'tilted40'),(5,'front-circle')]:
                options=['--trajectory',name,'--radius-tenths','80','--eccentricity-tenths','35','--bearing','180']
                p=subprocess.run([str(self.binary),'audio','--algo','motion',*options,'--seconds','1'],
                                 env=variables,capture_output=True,text=True,timeout=8)
                self.assertEqual(p.returncode,0,p.stdout+p.stderr)
                final=[json.loads(s[13:]) for s in p.stdout.splitlines() if s.startswith('ENGINE_FINAL ')][-1]
                self.assertEqual(final['motion_type'],trajectory)
                self.assertEqual(final['motion_radius'],20)
                self.assertEqual(final['motion_bearing'],0)
                self.assertEqual(final['motion_eccentricity'],0)
                self.assertGreater(final['processed'],0)
                output=os.path.join(directory,name+'.wav')
                p=subprocess.run([str(self.binary),'file','--algo','motion',*options,
                                  '--input',str(ROOT/'tests/spatial/input.wav'),'--output',output,'--room','dry'],
                                 env=variables,capture_output=True,text=True,timeout=8)
                self.assertEqual(p.returncode,0,p.stdout+p.stderr)
                with wave.open(output,'rb') as audio:
                    outputs.append((audio.getparams(),audio.readframes(audio.getnframes())))
            self.assertEqual(outputs[0][0],outputs[1][0])
            self.assertNotEqual(outputs[0][1],outputs[1][1])

    def test_eccentric_circle_control_and_bounds(self):
        script=('1 hello\n'
                '100 2 set-motion 1 1 12000 30 40 15 10 60 0 1 0 0 10\n'
                '180 3 status\n'
                '210 4 set-motion 1 1 12000 30 40 15 10 60 0 1 1 0 10\n'
                '300 5 status\n'
                '330 6 set-motion 1 1 12000 30 40 15 10 60 0 1 0 1 0\n'
                '450 7 set-motion 1 1 12000 20 40 15 10 60 0 1 0 0 11\n'
                '480 8 set-motion 1 1 12000 70 40 15 10 60 0 1 0 0 11\n'
                '510 9 set-motion 1 1 12000 30 40 15 10 60 0 1 0 0\n'
                '540 10 set-motion 1 1 12000 30 40 15 10 60 0 1 0 0 10 99\n'
                '570 11 status\n600 12 stop\n')
        _, replies, _, final = self.run_engine(script, timeout_ms=1000)
        events = {r['id']: r for r in replies}
        self.assertEqual(events[2]['event'], 'applied')
        self.assertEqual(events[3]['motion_eccentricity'], 10)
        self.assertGreater(events[3]['motion_phase'], 0)
        self.assertEqual(events[4]['motion_paused'], 1)
        self.assertEqual(events[4]['motion_phase'], events[5]['motion_phase'])
        self.assertEqual(events[6]['event'], 'applied')
        self.assertEqual(events[6]['motion_eccentricity'], 0)
        for request in [7, 8, 9, 10]:
            self.assertFalse(events[request]['ok'])
        self.assertEqual(events[11]['motion_eccentricity'], 0)
        self.assertEqual(final['state'], 'stopped')

    def test_eccentric_cli_validation(self):
        for radius, eccentricity, valid in [(30, 10, True), (45, 35, True),
                                           (10, 0, True), (20, 11, False), (70, 11, False)]:
            args = ['--radius-tenths', str(radius), '--eccentricity-tenths', str(eccentricity)]
            for prefix in [['engine', '--mode', '14'], ['audio', '--algo', 'motion']]:
                p = subprocess.run([str(self.binary), *prefix, *args, '--check'],
                                   capture_output=True, text=True, timeout=3)
                self.assertEqual(p.returncode == 0, valid, p.stdout+p.stderr)
                self.assertNotIn('RPE init:', p.stdout+p.stderr)

    def test_eccentric_audio_forwarding_and_offline_render(self):
        import wave
        with tempfile.TemporaryDirectory(dir=BUILD) as directory:
            script = os.path.join(directory, 'stop-commands')
            with open(script, 'w') as commands:
                commands.write('1 hello\n300 2 stop\n')
            variables = dict(os.environ, EX04_CAPTURE_SWAP='0',
                             EX04_ENGINE_SCRIPT=script,
                             EX04_HRIR_ROOT=str(ROOT/'assets/hrir/mit_kemar'))
            options = ['--radius-tenths', '30', '--eccentricity-tenths', '10']
            p = subprocess.run([str(self.binary), 'audio', '--algo', 'motion', *options,
                                '--seconds', '1'], env=variables, capture_output=True, text=True, timeout=8)
            self.assertEqual(p.returncode, 0, p.stdout+p.stderr)
            final = [json.loads(s[13:]) for s in p.stdout.splitlines() if s.startswith('ENGINE_FINAL ')][-1]
            self.assertEqual(final['mode'], 14)
            self.assertEqual(final['motion_eccentricity'], 10)
            self.assertGreater(final['processed'], 0)
            outputs = []
            for eccentricity in [0, 10]:
                output = os.path.join(directory, 'circle-%d.wav' % eccentricity)
                p = subprocess.run([str(self.binary), 'file', '--algo', 'motion',
                                    '--input', str(ROOT/'tests/spatial/input.wav'), '--output', output,
                                    '--radius-tenths', '30', '--eccentricity-tenths', str(eccentricity),
                                    '--room', 'dry'], env=variables, capture_output=True, text=True, timeout=8)
                self.assertEqual(p.returncode, 0, p.stdout+p.stderr)
                with wave.open(output, 'rb') as audio:
                    outputs.append((audio.getparams(), audio.readframes(audio.getnframes())))
            self.assertEqual(outputs[0][0], outputs[1][0])
            self.assertNotEqual(outputs[0][1], outputs[1][1])

    def test_capture_mapping_default_override_wave_and_passthrough(self):
        for setting in [None, '0', '1']:
            expected=0 if setting=='0' else 1
            p,replies,waves,final=self.run_engine(
                '1 hello\n30 2 watch /tmp/map-wave\n200 3 status\n250 4 stop\n',
                EX04_CAPTURE_SWAP=setting)
            self.assertEqual(final['capture_swap'],expected)
            self.assertTrue(all(r['capture_swap']==expected for r in replies))
            self.assertTrue(waves)
            for packet in waves:
                pcm=packet['pcm']
                for i in range(0,len(pcm),4):
                    self.assertEqual(pcm[i:i+2],pcm[i+2:i+4])
                    self.assertLess(pcm[i] if expected else pcm[i+1],0)
                    self.assertGreater(pcm[i+1] if expected else pcm[i],0)
            self.assertEqual(p.stdout.count('CAPTURE_MAPPING'),1)
        _,_,waves,final=self.run_engine(
            '1 hello\n30 2 watch /tmp/recovered-wave\n250 3 stop\n',
            EX04_CAPTURE_SWAP='1',EX04_ENGINE_XRUN=1)
        self.assertEqual(final['capture_xruns'],1)
        self.assertEqual(final['capture_swap'],1)
        self.assertTrue(all(w['pcm'][0]<0 and w['pcm'][1]>0 for w in waves))
    def test_invalid_capture_mapping_rejected_before_engine_io(self):
        for setting in ['', '2', '01', 'true']:
            for args in [['engine'],['engine','--check'],
                         ['audio','--algo','room','--elevation','0','--azimuth','90']]:
                p=subprocess.run([str(self.binary),*args],
                    env=dict(os.environ,EX04_CAPTURE_SWAP=setting),capture_output=True,text=True,timeout=3)
                self.assertEqual(p.returncode,1,p.stdout+p.stderr)
                self.assertIn('EX04_CAPTURE_SWAP must be 0 or 1',p.stderr)
                self.assertNotIn('ENGINE_START',p.stdout)
                self.assertNotIn('RPE init:',p.stdout+p.stderr)
    def test_control_session_waves_partial_playback_and_restart(self):
        script=('1 hello\n30 2 watch /tmp/mock-wave\n40 RAW v1 old 3 stop\n'
                '45 4 set 3 -1 -1\n50 5 set 1 -1 -1\n550 6 status\n600 7 stop\n')
        for _ in range(2):
            p,replies,waves,final=self.run_engine(script)
            events={r['id']:r for r in replies}
            self.assertEqual(events[3]['event'],'stale_session')
            self.assertFalse(events[4]['ok'])
            self.assertEqual(events[5]['event'],'applied')
            self.assertEqual(events[5]['mode'],1)
            self.assertGreater(events[5]['applied_sequence'],0)
            self.assertEqual(final['state'],'stopped')
            self.assertEqual(final['processed'],final['played'])
            self.assertGreater(final['played'],0)
            self.assertLessEqual(final['queue_high_water'],4)
            self.assertTrue(waves)
            self.assertTrue(all(w['session']==final['session'] for w in waves))
            self.assertEqual([w['sequence'] for w in waves],sorted({w['sequence'] for w in waves}))
            for w in waves:
                self.assertEqual(len(w['pcm']),w['count']*4)
                self.assertLessEqual(w['count'],64)
                # Input is the real mock capture, not a generated UI waveform.
                self.assertGreaterEqual(w['pcm'][0],100)
                self.assertLessEqual(w['pcm'][1],-200)
    def test_removed_gain_modes_are_rejected(self):
        _,replies,_,final=self.run_engine('1 hello\n30 2 set 2 -1 -1\n'
                '60 3 set 4 -1 -1\n90 4 set 5 -1 -1\n150 5 stop\n')
        events={r['id']:r for r in replies}
        for request in [2,3,4]:
            self.assertFalse(events[request]['ok'])
        self.assertEqual(final['mode'],0)
        self.assertEqual(final['history_resets'],0)
        for mode in [2,4,5]:
            p=subprocess.run([str(self.binary),'engine','--mode',str(mode)],
                             capture_output=True,text=True,timeout=8)
            self.assertNotEqual(p.returncode,0,p.stdout+p.stderr)
            self.assertNotIn('RPE configured:',p.stdout)
    def test_room_full_config_soft_updates_and_stop_fade(self):
        _,replies,_,final=self.run_engine('1 hello\n30 2 set-room 13 32400 32490 2 10 80\n'
            '180 3 set-room 13 32400 32490 2 40 80\n'
            '340 4 set-room 13 32400 32490 1 40 80\n'
            '490 5 set-room 13 32400 32490 3 40 80\n'
            '540 6 set-room 13 32400 32490 1 40 81\n600 7 stop\n')
        events={r['id']:r for r in replies}
        for request in [2,3,4]: self.assertEqual(events[request]['event'],'applied')
        self.assertEqual(events[3]['distance_a'],40); self.assertEqual(events[3]['distance_b'],80)
        self.assertEqual(events[3]['history_resets'],1)
        self.assertEqual(events[4]['history_resets'],1)
        self.assertFalse(events[5]['ok']); self.assertFalse(events[6]['ok'])
        self.assertEqual(final['room'],1); self.assertEqual(final['distance_b'],80)
        self.assertEqual(final['stop_frames'],2205)
        self.assertEqual(final['playback_frames'],final['capture_frames']+2205)
        self.assertEqual(final['processed'],final['played'])
        self.assertEqual(final['clipped_samples'],0)
    def test_named_audio_room_dispatches_to_engine(self):
        with tempfile.TemporaryDirectory(dir=BUILD) as directory:
            script=os.path.join(directory,'commands')
            with open(script,'w') as f: f.write('1 hello\n200 2 stop\n')
            env=dict(os.environ,EX04_ENGINE_SCRIPT=script,EX04_HRIR_ROOT=str(ROOT/'assets/hrir/mit_kemar'))
            p=subprocess.run([str(self.binary),'audio','--algo','room','--elevation','0','--azimuth','0',
                '--room','hall','--distance','4.0'],env=env,capture_output=True,text=True,timeout=8)
            self.assertEqual(p.returncode,0,p.stdout+p.stderr)
            final=json.loads(next(line[13:] for line in p.stdout.splitlines() if line.startswith('ENGINE_FINAL ')))
            self.assertEqual(final['mode'],12); self.assertEqual(final['distance_a'],40)
            self.assertEqual(final['stop_frames'],2205)
            self.assertEqual(p.stdout.count('CAPTURE_MAPPING'),1)
            p=subprocess.run([str(self.binary),'audio','--algo','room','--elevation','0','--azimuth','0',
                '--output','unsupported.wav','--check'],capture_output=True,text=True)
            self.assertNotEqual(p.returncode,0); self.assertNotIn('ENGINE_START',p.stdout)
    def test_slow_wave_and_full_queue_do_not_block(self):
        _,replies,_,final=self.run_engine('1 hello\n30 2 watch /tmp/slow\n350 3 status\n450 4 stop\n',
                                       EX04_ENGINE_FAST_INPUT=1,EX04_ENGINE_SLOW_WAVE=1,
                                       EX04_ENGINE_SLOW_PLAYBACK=1,EX04_ENGINE_XRUN=1)
        self.assertGreater(final['dropped'],0)
        self.assertGreater(final['wave_dropped'],0)
        self.assertEqual(final['queue_high_water'],4)
        self.assertGreater(final['played'],0)
        self.assertTrue(any(r['id']==3 and r['ok'] for r in replies))
        # Inject a discontinuity explicitly; dropped frames only require a
        # reset when another input block is accepted after the drop.
        self.assertEqual(final['capture_xruns'],1)
        self.assertGreater(final['history_resets'],0)
    def test_config_hrir_modes_and_transition(self):
        _,replies,waves,final=self.run_engine('1 hello\n5 2 watch /tmp/wave\n'
                '35 3 set 10 32400 -1\n180 4 set 11 32400 32490\n'
                '340 5 set 1 -1 -1\n420 6 set 6 -1 -1\n430 7 set 7 -1 -1\n'
                '440 8 set 9 -1 -1\n500 9 stop\n',EX04_ENGINE_INPUT_INTERVAL_US=100000)
        applied=[r for r in replies if r['event']=='applied']
        self.assertEqual([r['mode'] for r in applied],[10,11,1])
        for rejected_id in (6,7,8):
            self.assertTrue(any(r['id']==rejected_id and r['event']=='invalid_request' for r in replies))
        self.assertEqual(final['mode'],1)
        self.assertEqual(final['history_resets'],3)
        # The first output sample at each reset holds the previous block's
        # last sample; initial constant passthrough input is exactly known.
        changed=next(w for w in waves if w['sequence']==applied[0]['applied_sequence'])
        previous=next(w for w in waves if w['sequence']==changed['sequence']-1)
        self.assertEqual(changed['pcm'][2:4],previous['pcm'][-2:])
    def test_xruns_are_counted(self):
        _,_,_,final=self.run_engine('1 hello\n200 2 stop\n',EX04_ENGINE_XRUN=1)
        self.assertEqual(final['capture_xruns'],1)
        self.assertEqual(final['playback_xruns'],1)
    def test_rejected_hrir_busy_and_cancel(self):
        with tempfile.TemporaryDirectory(dir=BUILD) as empty:
            _,replies,_,final=self.run_engine('1 hello\n30 2 set 10 32400 -1\n150 3 stop\n',
                                             EX04_HRIR_ROOT=empty)
            self.assertTrue(any(r['event']=='hrir_rejected' for r in replies))
            self.assertEqual(final['mode'],0)
        _,replies,_,_=self.run_engine('1 hello\n30 2 set 1 -1 -1\n30 3 set 0 -1 -1\n200 4 stop\n')
        self.assertTrue(any(r['id']==3 and r['event']=='busy' for r in replies))
        _,replies,_,_=self.run_engine('1 hello\n30 2 set 1 -1 -1\n30 3 stop\n')
        self.assertTrue(any(r['id']==2 and r['event']=='canceled' for r in replies))
        _,replies,_,final=self.run_engine('1 hello\n30 2 set 1 -1 -1\n',expected=1,
                                         EX04_MOCK_FAIL='reconfigure')
        self.assertTrue(any(r['event']=='dsp_failed' for r in replies))
        self.assertEqual(final['state'],'failed')
    def test_device_failure_and_no_progress_timeout(self):
        for name in ['CAPTURE_FAIL','PLAYBACK_FAIL','CAPTURE_STALL','PLAYBACK_STALL','DRAIN_STALL']:
            with self.subTest(name=name):
                p,_,_,final=self.run_engine('1 hello\n100 2 stop\n' if name=='DRAIN_STALL'
                    else '1 hello\n',expected=1,**{'EX04_ENGINE_'+name:1})
                self.assertEqual(final['state'],'failed')
    def test_dsp_failures_and_watchdog(self):
        for failure in ['init','process','delete']:
            with self.subTest(failure=failure):
                self.run_engine('1 hello\n100 2 stop\n',expected=1,EX04_MOCK_FAIL=failure)
        p,_,_,final=self.run_engine('1 hello\n',expected=124,EX04_MOCK_FAIL='hang')
        self.assertIn('ENGINE_DSP_TIMEOUT',p.stderr)
        self.assertIn('MOCK_SOCKET_UNLINKED',p.stdout)
        self.assertIsNone(final)
    def test_cli_check_and_rejection(self):
        for args,code in [(['--check'],0),(['--check','--mode','3'],2),
                          (['--check','--mode','6'],2),(['--check','--mode','7'],2),
                          (['--check','--mode','9'],2),
                          (['--check','--mode','10','--a','123'],2),
                          (['--check','--timeout-ms','0'],2),
                          (['--check','--startup-timeout-ms','0'],2),
                          (['--check','--socket','relative'],2)]:
            p=subprocess.run([str(self.binary),'engine',*args],capture_output=True,text=True)
            self.assertEqual(p.returncode,code,p.stdout+p.stderr)

    def test_startup_timeout_is_separate_from_running_timeout(self):
        # Discovery may legitimately wait longer than a running DSP call.
        _,_,_,final=self.run_engine('1 hello\n650 2 stop\n',timeout_ms=100,
            startup_timeout_ms=1500,EX04_MOCK_INIT_DELAY_MS=300)
        self.assertGreater(final['played'],0)
        p,_,_,_=self.run_engine('1 hello\n',expected=124,timeout_ms=500,
            startup_timeout_ms=100,EX04_MOCK_INIT_DELAY_MS=300)
        self.assertIn('phase=startup timeout_ms=100',p.stderr)

    def test_engine_multi_hrir_ku100(self):
        hrir_parent = str(ROOT / 'assets/hrir')
        # Valid KU100-only direction (-75, 0) => code 5400
        _, replies, _, final = self.run_engine(
            '1 hello\n40 2 set-room 12 5400 -1 1 10 10\n160 3 set-room 12 18045 -1 1 10 10\n240 4 stop\n',
            extra=['--hrir', 'ku100'], EX04_HRIR_ROOT=hrir_parent)
        self.assertTrue(any(r['id'] == 2 and r['event'] == 'applied' and r['hrir'] == 'ku100' for r in replies), replies)
        self.assertTrue(any(r['id'] == 3 and r['event'] == 'invalid_request' for r in replies), replies)
        self.assertEqual(final['hrir'], 'ku100')
        self.assertEqual(final['a'], 5400)
        # Reject invalid/missing HRIR set at check time
        for bad in ('../bad', 'does_not_exist'):
            p = subprocess.run([str(self.binary), 'engine', '--check', '--hrir', bad],
                               env=dict(os.environ, EX04_HRIR_ROOT=hrir_parent),
                               capture_output=True, text=True)
            self.assertEqual(p.returncode, 2, p.stdout + p.stderr)

if __name__=='__main__': unittest.main(verbosity=2)
