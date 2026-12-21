#!/usr/bin/env python3
"""Actual POSIX sockets + production event loop/I/O + RPE/Q15 FIR, mock ALSA/TI.
Run on Linux. These tests do not prove a real ALSA device or TI ABI works.
"""
import json
import os
from pathlib import Path
import socket
import signal
import importlib.util
import subprocess
import tempfile
import time
import unittest
from build_tests import build, BUILD, ROOT

@unittest.skipUnless(os.name=='posix','requires POSIX AF_UNIX and ALSA test driver')
class PosixTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        build()
        cls.binary=BUILD/'engine_posix'
        sources=['host/app/main.c','host/engine/audioEngine.c','host/engine/engineIo.c',
                 'host/engine/engineCli.c','host/rpe/rpeDsp.c','host/rpe/hrirLoader.c','host/rpe/hrirCatalog.c',
                 'host/audio/audioWav.c','dsp/rpe/sphdec1_copy.c','dsp/rpe/RpeSpatial.c',
                 'dsp/dsp_spatial.c','dsp/dsp_room.c', 'dsp/dsp_motion.c','tests/rpe/mock_transport.c','tests/rpe/mock_audio.c',
                 'tests/rpe/mock_alsa.c']
        subprocess.run([os.environ.get('CC','gcc'),'-std=c99','-O2','-Wall','-Wextra','-Werror',
            '-Wformat-truncation=2','-D_FORTIFY_SOURCE=2','-DEX04_ENGINE','-DEX04_ENGINE_CLI',
            '-DEX04_USE_RPE','-DEX04_EXTERNAL_HRIR','-DPLATFORM_DM8168',
            '-I'+str(ROOT/'tests/rpe/mock_alsa'),'-I'+str(BUILD/'include'),'-I'+str(ROOT),
            *[str(ROOT/s) for s in sources],'-pthread','-lrt','-lm','-o',str(cls.binary)],check=True)
        cls.pcmProbe=BUILD/'pcm_flow_probe'
        subprocess.run([os.environ.get('CC','gcc'),'-std=c99','-O2','-Wall','-Wextra','-Werror',
            '-I'+str(ROOT/'tests/rpe/mock_alsa'),str(ROOT/'host/engine/engineIo.c'),
            str(ROOT/'tests/rpe/mock_alsa.c'),str(ROOT/'tests/rpe/pcm_flow_probe.c'),
            '-o',str(cls.pcmProbe)],check=True)
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory(prefix='ex04-engine-')
        self.directory=Path(self.temp.name)
        self.path=str(self.directory/'engine.sock')
        self.env=dict(os.environ,EX04_CAPTURE_SWAP='0',EX04_HRIR_ROOT=str(ROOT/'assets/hrir/mit_kemar'))
        self.process=None
        self.client=socket.socket(socket.AF_UNIX,socket.SOCK_DGRAM)
        self.client.bind(str(self.directory/'client.sock'));self.client.settimeout(3)
        self.id=1
    def tearDown(self):
        if self.process and self.process.poll() is None:
            self.process.kill();self.process.communicate(timeout=3)
        self.client.close();self.temp.cleanup()
    def start(self,**env):
        self.env.update(env)
        self.process=subprocess.Popen([str(self.binary),'engine','--socket',self.path,
            '--timeout-ms','500'],env=self.env,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
        for _ in range(300):
            if os.path.exists(self.path): break
            if self.process.poll() is not None: self.fail(str(self.process.communicate()))
            time.sleep(.01)
        self.client.connect(self.path)
        hello=self.send('hello',session='-'); self.session=hello['session']
        for _ in range(100):
            if self.send('status')['state']=='running': return
            time.sleep(.01)
        self.fail('engine never entered running state')
    def send(self,command,session=None):
        self.id+=1
        self.client.send(('v1 %s %d %s'%(session or self.session,self.id,command)).encode())
        reply=json.loads(self.client.recv(4096));self.assertEqual(reply['id'],self.id)
        return reply
    def finish(self):
        self.assertTrue(self.send('stop')['ok'])
        out,err=self.process.communicate(timeout=4)
        self.assertEqual(self.process.returncode,0,out+err)
        self.assertFalse(os.path.exists(self.path))
        return json.loads(next(s[13:] for s in out.splitlines() if s.startswith('ENGINE_FINAL ')))
    def test_real_datagrams_config_and_slow_consumer(self):
        self.start()
        self.assertEqual(os.stat(self.path).st_mode&0o777,0o600)
        wave=socket.socket(socket.AF_UNIX,socket.SOCK_DGRAM)
        wave.settimeout(2);wavepath=str(self.directory/'wave.sock');wave.bind(wavepath)
        try:
            self.assertTrue(self.send('watch '+wavepath)['ok'])
            first=json.loads(wave.recv(4096));self.assertEqual(first['pcm'][:2],[1000,-2000])
            changed=self.send('set 1 -1 -1');self.assertEqual(changed['event'],'applied')
            deadline=time.monotonic()+2
            while time.monotonic()<deadline:
                data=json.loads(wave.recv(4096))
                if data['sequence']>changed['applied_sequence']:
                    self.assertEqual(data['pcm'][:4],[1000,-2000,-2000,1000]);break
            else: self.fail('new mode missing from waveform')
            # Linux hosts have different max_dgram_qlen values. Fill this
            # consumer's queue explicitly rather than assuming a default 10.
            fillers=[]
            try:
                # A sender's SO_SNDBUF may fill before the peer queue does.
                # Several live senders saturate the receiver independently.
                for _ in range(16):
                    filler=socket.socket(socket.AF_UNIX,socket.SOCK_DGRAM)
                    filler.setblocking(False);fillers.append(filler)
                    filler.setsockopt(socket.SOL_SOCKET,socket.SO_SNDBUF,4*1024*1024)
                    for _ in range(10000):
                        try: filler.sendto(b'fill',wavepath)
                        except BlockingIOError: break
                    else: self.fail('wave receive queue did not become bounded')
                time.sleep(.15)
                status=self.send('status')
            finally:
                for filler in fillers: filler.close()
            self.assertGreater(status['wave_dropped'],0,status)
            self.assertGreater(status['played'],0)
            self.assertEqual(status['dropped'],0)
            final=self.finish();self.assertEqual(final['processed'],final['played'])
        finally: wave.close()
    def test_room_datagrams_distance_preserves_history_and_stop_segment(self):
        self.start()
        result=self.send('set-room 13 32670 32490 2 10 80')
        self.assertEqual(result['event'],'applied')
        resets=result['history_resets']
        time.sleep(.15)
        result=self.send('set-room 13 32670 32490 2 40 80')
        self.assertEqual(result['distance_a'],40); self.assertEqual(result['distance_b'],80)
        self.assertEqual(result['history_resets'],resets)
        self.assertFalse(self.send('set-room 13 32670 32490 2 40 81')['ok'])
        time.sleep(.15)
        status=self.send('status'); self.assertEqual(status['transition'],0)
        self.assertGreater(status['steady_max_us'],0)
        self.assertEqual(status['configure_calls'],2)
        final=self.finish(); self.assertEqual(final['stop_frames'],2205)
        self.assertEqual(final['playback_frames'],final['capture_frames']+2205)
    def test_stale_session_malformed_packets_and_cli_helpers(self):
        self.start()
        self.assertFalse(self.send('stop',session='old')['ok'])
        self.assertFalse(self.send('set 10 123 -1')['ok'])
        for mode in [2,4,5]:
            self.assertFalse(self.send('set %d -1 -1'%mode)['ok'])
        self.client.send(b'x'*600) # oversized datagram is discarded in full
        self.assertTrue(self.send('status')['ok'])
        p=subprocess.run([str(self.binary),'engine-ctl',self.path,'set','1','-1','-1'],
                         capture_output=True,text=True,timeout=3)
        self.assertEqual(p.returncode,0,p.stdout+p.stderr)
        self.assertEqual(json.loads(p.stdout)['mode'],1)
        tapPath=str(self.directory/'tap.sock')
        tap=subprocess.Popen([str(self.binary),'engine-tap',tapPath,'2','1'],
                             stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
        try:
            for _ in range(100):
                if os.path.exists(tapPath): break
                time.sleep(.01)
            self.assertTrue(self.send('watch '+tapPath)['ok'])
            out,err=tap.communicate(timeout=4)
            self.assertEqual(tap.returncode,0,err)
            self.assertTrue(out.strip())
            self.assertTrue(all(json.loads(line)['session']==self.session for line in out.splitlines()))
            self.assertFalse(os.path.exists(tapPath))
        finally:
            if tap.poll() is None: tap.kill();tap.communicate()
        self.finish()
    def test_default_capture_mapping_with_production_alsa_read_and_socket(self):
        self.env.pop('EX04_CAPTURE_SWAP')
        self.start()
        self.assertEqual(self.send('status')['capture_swap'],1)
        wave=socket.socket(socket.AF_UNIX,socket.SOCK_DGRAM)
        wave.settimeout(2); wavepath=str(self.directory/'mapped.sock'); wave.bind(wavepath)
        try:
            self.assertTrue(self.send('watch '+wavepath)['ok'])
            packet=json.loads(wave.recv(4096))
            self.assertEqual(packet['pcm'][:4],[-2000,1000,-2000,1000])
        finally:
            wave.close()
        self.assertEqual(self.finish()['capture_swap'],1)
    def test_existing_socket_path_is_preserved(self):
        Path(self.path).write_text('keep')
        p=subprocess.run([str(self.binary),'engine','--socket',self.path],env=self.env,
                         capture_output=True,text=True,timeout=3)
        self.assertNotEqual(p.returncode,0)
        self.assertEqual(Path(self.path).read_text(),'keep')
    def test_legacy_partial_time_header_and_repeatable_patch(self):
        # Model the old partial-time include guard mechanism, not the TI ABI.
        # Use the real native time declarations; do not invent clock constants.
        spec=importlib.util.spec_from_file_location('clockfix',ROOT/'tools/rpe/fix_clock_include.py')
        clockfix=importlib.util.module_from_spec(spec);spec.loader.exec_module(clockfix)
        source=(ROOT/'host/engine/engineIo.c').read_text()
        old=source.replace(clockfix.PREFIX,'#define _POSIX_C_SOURCE 200809L\n')
        old=old.replace('#include <unistd.h>\n','#include <unistd.h>\n#include <time.h>\n')
        self.assertEqual(clockfix.fix_source(old),source)
        self.assertEqual(clockfix.fix_source(source),source)
        with self.assertRaises(ValueError): clockfix.fix_source('unexpected input')
        include=self.directory/'include';(include/'alsa').mkdir(parents=True)
        (include/'time.h').write_text('''#ifndef EX04_LEGACY_TIME_ONCE
#define EX04_LEGACY_TIME_ONCE
#include_next <time.h>
#ifdef __need_timespec
#undef CLOCK_MONOTONIC
#endif
#endif
''')
        (include/'alsa/asoundlib.h').write_text('#define __need_timespec\n#include <time.h>\n'
            '#undef __need_timespec\n#include "'+str(ROOT/'tests/rpe/mock_alsa/alsa/asoundlib.h')+'"\n')
        flags=[os.environ.get('CC','gcc'),'-std=c99','-Wall','-Wextra','-Werror',
               '-I'+str(include),'-I'+str(ROOT/'host/engine'),'-fsyntax-only']
        for name,text,success in [('old',old,False),('fixed',source,True)]:
            path=self.directory/(name+'.c');path.write_text(text)
            result=subprocess.run([*flags,str(path)],capture_output=True,text=True)
            if success: self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            else:
                self.assertNotEqual(result.returncode,0)
                self.assertIn('CLOCK_MONOTONIC',result.stderr)
    def test_legacy_stdio_feature_gate_and_repeatable_patch(self):
        # Model a legacy libc C99 declaration gate; native tests cannot prove TI ABI.
        spec=importlib.util.spec_from_file_location('headerfix',ROOT/'tools/rpe/fix_engine_headers.py')
        headerfix=importlib.util.module_from_spec(spec);spec.loader.exec_module(headerfix)
        source=(ROOT/'host/engine/engineCli.c').read_text()
        old=source.removeprefix(headerfix.PREFIX)
        self.assertNotEqual(old,source)
        self.assertEqual(headerfix.fix_cli(old),source)
        self.assertEqual(headerfix.fix_cli(source),source)
        with self.assertRaises(ValueError): headerfix.fix_cli(old.replace('#include <stdio.h>',''))
        include=self.directory/'include';include.mkdir()
        (include/'stdio.h').write_text('''#ifndef EX04_LEGACY_STDIO_ONCE
#define EX04_LEGACY_STDIO_ONCE
#if !defined(_ISOC99_SOURCE) && (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 199901L)
#define EX04_HIDE_SNPRINTF
#define snprintf ex04_hidden_snprintf
#endif
#include_next <stdio.h>
#ifdef EX04_HIDE_SNPRINTF
#undef snprintf
#endif
#endif
''')
        for mode in ['gnu90','gnu99']:
            for name,text in [('old',old),('fixed',source)]:
                path=self.directory/(name+'.c');path.write_text(text)
                result=subprocess.run([os.environ.get('CC','gcc'),'-std='+mode,
                    '-Wall','-Wextra','-Werror=implicit-function-declaration',
                    '-I'+str(include),'-I'+str(ROOT/'host/engine'),'-fsyntax-only',str(path)],
                    capture_output=True,text=True)
                if mode=='gnu90' and name=='old':
                    self.assertNotEqual(result.returncode,0)
                    self.assertIn('snprintf',result.stderr)
                else: self.assertEqual(result.returncode,0,result.stdout+result.stderr)
    def test_engine_sources_in_vendor_language_modes(self):
        for mode in [None,'gnu90','gnu99']:
            for name in ['audioEngine.c','engineIo.c','engineCli.c']:
                flags=['-std='+mode] if mode else []
                result=subprocess.run([os.environ.get('CC','gcc'),*flags,'-Wall','-Wextra',
                    '-Werror=implicit-function-declaration',
                    '-I'+str(ROOT/'tests/rpe/mock_alsa'),'-fsyntax-only',
                    str(ROOT/'host/engine'/name)],capture_output=True,text=True)
                self.assertEqual(result.returncode,0,str((mode,name))+result.stdout+result.stderr)
    def test_cooperative_signals_and_new_session(self):
        sessions=[]
        for sig in [signal.SIGINT,signal.SIGTERM]:
            self.start();sessions.append(self.session)
            time.sleep(.06)
            self.process.send_signal(sig)
            out,err=self.process.communicate(timeout=4)
            self.assertEqual(self.process.returncode,0,out+err)
            self.assertFalse(os.path.exists(self.path))
            final=json.loads(next(s[13:] for s in out.splitlines() if s.startswith('ENGINE_FINAL ')))
            self.assertEqual(final['state'],'stopped')
            self.assertEqual(final['processed'],final['played'])
        self.assertNotEqual(sessions[0],sessions[1])
    def test_open_and_prepare_failure_release_socket(self):
        for extra in [['--capture','!missing'],['--playback','!missing'],[]]:
            env=dict(self.env)
            if not extra: env['EX04_ALSA_PREPARE_FAIL']='1'
            p=subprocess.run([str(self.binary),'engine','--socket',self.path,*extra],
                             env=env,capture_output=True,text=True,timeout=3)
            self.assertNotEqual(p.returncode,0,p.stdout+p.stderr)
            self.assertFalse(os.path.exists(self.path))
    def test_negotiated_16k_buffer_capture_and_playback(self):
        spec=importlib.util.spec_from_file_location('bufferfix',ROOT/'tools/rpe/fix_alsa_buffer.py')
        bufferfix=importlib.util.module_from_spec(spec);spec.loader.exec_module(bufferfix)
        source=(ROOT/'host/engine/engineIo.c').read_text()
        self.assertEqual(bufferfix.fix_source(source.replace(bufferfix.NEW,bufferfix.OLD)),source)
        self.assertEqual(bufferfix.fix_source(source),source)
        with self.assertRaises(ValueError): bufferfix.fix_source('unexpected source')
        protocol=(ROOT/'host/engine/PROTOCOL.md').read_text()
        self.assertEqual(bufferfix.fix_protocol(protocol.replace(bufferfix.PROTOCOL_NEW,bufferfix.PROTOCOL_OLD)),protocol)
        self.assertEqual(bufferfix.fix_protocol(protocol),protocol)
        with self.assertRaises(ValueError): bufferfix.fix_protocol('unexpected protocol')
        for capture,playback in [('16384','4096'),('4096','16384'),('16384','16384')]:
            p=subprocess.run([str(self.binary),'engine','--socket',self.path,'--seconds','1'],
                env=dict(self.env,EX04_ALSA_CAPTURE_BUFFER=capture,EX04_ALSA_PLAYBACK_BUFFER=playback),
                capture_output=True,text=True,timeout=4)
            self.assertEqual(p.returncode,0,p.stdout+p.stderr)
            self.assertIn('stream=capture rate=44100 period=1024 buffer='+capture,p.stdout)
            self.assertIn('stream=playback rate=44100 period=1024 buffer='+playback,p.stdout)
            final=json.loads(next(s[13:] for s in p.stdout.splitlines() if s.startswith('ENGINE_FINAL ')))
            self.assertGreater(final['processed'],0)
            self.assertEqual(final['processed'],final['played'])
            self.assertLessEqual(final['queue_high_water'],4)
            self.assertEqual(final['state'],'stopped')
            self.assertFalse(os.path.exists(self.path))
    def test_invalid_period_and_buffer_are_still_rejected(self):
        for extra in [{'EX04_ALSA_PERIOD':'512'}, {'EX04_ALSA_CAPTURE_BUFFER':'1024'},
                      {'EX04_ALSA_CAPTURE_BUFFER':'32768'}, {'EX04_ALSA_PLAYBACK_BUFFER':'32768'}]:
            p=subprocess.run([str(self.binary),'engine','--socket',self.path],
                env=dict(self.env,**extra),capture_output=True,text=True,timeout=3)
            self.assertNotEqual(p.returncode,0,p.stdout+p.stderr)
            self.assertIn('ENGINE_FORMAT_REJECT',p.stderr)
            self.assertFalse(os.path.exists(self.path))
    def test_legacy_nonblocking_drain_preserves_all_queued_frames(self):
        p=subprocess.run([str(self.binary),'engine','--socket',self.path,'--seconds','1'],
            env=dict(self.env,EX04_ALSA_LEGACY_DRAIN='1',EX04_ALSA_CAPTURE_BUFFER='16384',
                     EX04_ALSA_PLAYBACK_BUFFER='16384'),capture_output=True,text=True,timeout=5)
        self.assertEqual(p.returncode,0,p.stdout+p.stderr)
        self.assertIn('ENGINE_DRAIN_DONE',p.stdout)
        final=json.loads(next(s[13:] for s in p.stdout.splitlines() if s.startswith('ENGINE_FINAL ')))
        self.assertGreater(final['played'],0)
        self.assertEqual(final['processed'],final['played'])
        line=next(s for s in p.stdout.splitlines() if s.startswith('MOCK_PLAYBACK '))
        values=dict(s.split('=') for s in line.split()[1:])
        self.assertEqual(values['written'],values['consumed'],line)
        self.assertEqual(values['remaining'],'0',line)
        self.assertFalse(os.path.exists(self.path))
    def test_capture_waits_for_period_instead_of_processing_tiny_reads(self):
        p=subprocess.run([str(self.binary),'engine','--socket',self.path,'--seconds','1'],
            env=dict(self.env,EX04_ALSA_SHORT_READS='1'),capture_output=True,text=True,timeout=4)
        self.assertEqual(p.returncode,0,p.stdout+p.stderr)
        final=json.loads(next(s[13:] for s in p.stdout.splitlines() if s.startswith('ENGINE_FINAL ')))
        self.assertGreater(final['capture_frames'],30000)
        self.assertLess(final['processed'],64,final)
        self.assertEqual(final['capture_frames'],final['captured']*1024,final)
    def test_pcm_drain_errors_and_timeout_remain_visible(self):
        for extra in [{'EX04_ALSA_DELAY_FAIL':'1'}, {'EX04_ALSA_DRAIN_STALL':'1'},
                      {'EX04_ALSA_DRAIN_SUSPEND':'1'}]:
            p=subprocess.run([str(self.binary),'engine','--socket',self.path,'--seconds','1','--timeout-ms','500'],
                env=dict(self.env,EX04_ALSA_LEGACY_DRAIN='1',**extra),
                capture_output=True,text=True,timeout=4)
            self.assertNotEqual(p.returncode,0,p.stdout+p.stderr)
            self.assertIn('ENGINE_DRAIN_FAILED',p.stderr)
            if 'EX04_ALSA_DELAY_FAIL' in extra:
                self.assertIn('ENGINE_PCM_DRAIN_FAILED stage=delay',p.stderr)
            elif 'EX04_ALSA_DRAIN_SUSPEND' in extra:
                self.assertIn('ENGINE_PCM_DRAIN_FAILED stage=state',p.stderr)
            else:
                self.assertIn('ENGINE_DRAIN_WAIT',p.stderr)
                self.assertGreater(p.stderr.count('ENGINE_DRAIN_WAIT'),1)
            self.assertFalse(os.path.exists(self.path))
        p=subprocess.run([str(self.binary),'engine','--socket',self.path],
            env=dict(self.env,EX04_ALSA_SW_FAIL='1'),capture_output=True,text=True,timeout=3)
        self.assertNotEqual(p.returncode,0,p.stdout+p.stderr)
        self.assertIn('ENGINE_PCM_FAILED',p.stderr)
        self.assertFalse(os.path.exists(self.path))
    def test_empty_and_short_prefill_tail_and_async_drain(self):
        for frames,extra in [('0',{'EX04_ALSA_LEGACY_DRAIN':'1'}),
                             ('256',{'EX04_ALSA_LEGACY_DRAIN':'1'}),
                             ('1024',{'EX04_ALSA_LEGACY_DRAIN':'1'}),
                             ('256',{'EX04_ALSA_ASYNC_DRAIN':'1'})]:
            p=subprocess.run([str(self.pcmProbe),self.path,frames],env=dict(self.env,**extra),
                             capture_output=True,text=True,timeout=2)
            self.assertEqual(p.returncode,0,p.stdout+p.stderr)
            self.assertIn('PCM_PROBE frames='+frames+' drained=1',p.stdout)
            if 'EX04_ALSA_LEGACY_DRAIN' in extra:
                line=next(s for s in p.stdout.splitlines() if s.startswith('MOCK_PLAYBACK '))
                self.assertIn('written='+frames+' consumed='+frames+' remaining=0',line)
            self.assertFalse(os.path.exists(self.path))
    def test_format_rejected_and_watchdog_socket_cleanup(self):
        p=subprocess.run([str(self.binary),'engine','--socket',self.path],
            env=dict(self.env,EX04_ALSA_BAD_RATE='1'),capture_output=True,text=True,timeout=3)
        self.assertNotEqual(p.returncode,0);self.assertIn('ENGINE_FORMAT_REJECT',p.stderr)
        self.assertFalse(os.path.exists(self.path))
        self.start(EX04_MOCK_FAIL='hang')
        out,err=self.process.communicate(timeout=3)
        self.assertEqual(self.process.returncode,124,out+err)
        self.assertFalse(os.path.exists(self.path))

if __name__=='__main__': unittest.main(verbosity=2)
