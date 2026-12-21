#!/usr/bin/env python3
"""Native regression: actual host main + RPE adapter + DSP codec, mocked TI IPC.

Does not validate vendor ABI, cache hardware, firmware loading, or board audio.
"""
import contextlib
import io
import importlib.util
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from build_tests import build, BUILD, ROOT
spec = importlib.util.spec_from_file_location('verify', ROOT / 'tools/rpe/verify_offline.py')
verify = importlib.util.module_from_spec(spec); spec.loader.exec_module(verify)
class RpeTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.binary = build()
        cls.temp = tempfile.TemporaryDirectory(dir=BUILD, prefix='run-')
        cls.directory = Path(cls.temp.name)
        cls.fixtures = cls.directory / 'fixtures'
        cls.results = cls.directory / 'results'; cls.results.mkdir()
        cls.root = ROOT / 'assets/hrir/mit_kemar'
        verify.fixtures(cls.root, cls.fixtures)
    @classmethod
    def tearDownClass(cls): cls.temp.cleanup()
    def run_app(self, arguments, failure=None, root=None):
        env = dict(os.environ, EX04_HRIR_ROOT=str(root or self.root))
        env.pop('EX04_MOCK_FAIL', None)
        if failure: env['EX04_MOCK_FAIL'] = failure
        return subprocess.run([str(self.binary), *map(str, arguments)], env=env,
                              capture_output=True, text=True, timeout=15)
    def file_args(self, name='input.wav', output='single-a.wav', algo='spatial', direction=(0, 0)):
        args = ['file', '--input', self.fixtures/name, '--output', self.results/output, '--algo', algo]
        if algo == 'spatial' and direction is not None:
            args += ['--elevation', str(direction[0]), '--azimuth', str(direction[1])]
        return args
    def test_reference_modes(self):
        for name, mode, a, b, tolerance in verify.CASES:
            args = self.file_args('dual-input.wav' if b else 'input.wav', name+'.wav', mode, direction=None)
            if mode == 'spatial': args += ['--elevation', str(a[0]), '--azimuth', str(a[1])]
            if mode == 'dual': args += ['--a-elevation', str(a[0]), '--a-azimuth', str(a[1]), '--b-elevation', str(b[0]), '--b-azimuth', str(b[1])]
            p = self.run_app(args)
            self.assertEqual(p.returncode, 0, p.stdout+p.stderr)
            self.assertIn('MOCK_CLEANUP_OK', p.stdout)
        self.assertTrue(verify.compare(self.fixtures, self.results, self.directory/'comparison.json'))
    def test_failures_release_resources(self):
        stages = {'init':'Rpe_init', 'create':'Rpe_create', 'control_desc':'acquire-control',
                  'getbufinfo':'GETBUFINFO-handshake', 'version':'GETBUFINFO-handshake',
                  'process_desc':'acquire-process', 'region':'SharedRegion_getEntry',
                  'cache':'SharedRegion_getEntry', 'heap':'SharedRegion_getHeap',
                  'alloc1':'allocate-PCM', 'alloc2':'allocate-PCM', 'alloc3':'configure-HRIR',
                  'translate':'configure-HRIR', 'config_ack':'configure-HRIR'}
        for failure in ['init','create','control_desc','process_desc','alloc1','alloc2',
                        'alloc3','translate','config_ack','cache','version','process','length','delete',
                        'getbufinfo','region','heap']:
            with self.subTest(failure=failure):
                p = self.run_app(self.file_args(), failure)
                self.assertNotEqual(p.returncode, 0)
                self.assertIn('MOCK_CLEANUP_OK', p.stdout, p.stdout+p.stderr)
                if failure in stages:
                    self.assertIn('RPE initialization/configuration failed: stage='+stages[failure],p.stderr)
        p = self.run_app(self.file_args(), 'getbufinfo')
        self.assertIn('rc=-1 extended=-1',p.stderr)
    def test_smoke_compatibility(self):
        for mode in ['passthrough','swap']:
            p = self.run_app(['smoke','--algo',mode])
            self.assertEqual(p.returncode,0,p.stdout+p.stderr)
    def test_removed_gain_commands_are_rejected(self):
        aliases = ['gain2','gain_x2','x2','2','gain3','gain_x3','x3','4',
                   'gain5','gain_x5','x5','5']
        for alias in aliases:
            for arguments in [['smoke',alias], ['smoke','--algo',alias]]:
                with self.subTest(arguments=arguments):
                    p = self.run_app(arguments)
                    self.assertNotEqual(p.returncode,0,p.stdout+p.stderr)
                    self.assertNotIn('RPE configured:',p.stdout)
    def test_removed_speed_commands_are_rejected(self):
        for alias in ['speed2', 'speed_x2', '2x', '3']:
            for args in [['smoke', alias], ['smoke', '--algo', alias],
                         self.file_args(algo=alias, direction=None), ['audio', '--algo', alias]]:
                with self.subTest(args=args):
                    p = self.run_app(args)
                    self.assertNotEqual(p.returncode, 0, p.stdout+p.stderr)
                    self.assertNotIn('RPE configured:', p.stdout)

    def test_removed_fixed_direction_commands_are_rejected(self):
        aliases = ['spatial40', 'spatial_40e045', '40e045', '6',
                   'spatial60', 'spatial_60e250', '60e250', '7',
                   'dual4060', 'dual_60_40', '9']
        for alias in aliases:
            for args in [['smoke', alias], ['smoke', '--algo', alias],
                         self.file_args(algo=alias, direction=None), ['audio', '--algo', alias]]:
                with self.subTest(args=args):
                    p = self.run_app(args)
                    self.assertNotEqual(p.returncode, 0, p.stdout+p.stderr)
                    self.assertNotIn('RPE configured:', p.stdout)
        for args in [['file', self.fixtures/'input.wav', self.results/'rejected.wav', 'dual'],
                     ['audio', '0', self.results/'rejected.wav', 'dual']]:
            with self.subTest(args=args):
                p = self.run_app(args)
                self.assertNotEqual(p.returncode, 0, p.stdout+p.stderr)
                self.assertNotIn('RPE configured:', p.stdout)

    def test_short_blocks_and_tail(self):
        _, _, data = verify.read_wav(self.fixtures/'input.wav')
        h = verify.pair(self.root, (0, 0))
        for frames in [1,17,511,512,1023,1024,1025]:
            with self.subTest(frames=frames):
                verify.write_wav(self.fixtures/'short.wav', data[:frames*2])
                p = self.run_app(self.file_args('short.wav','short.wav'))
                self.assertEqual(p.returncode,0,p.stdout+p.stderr)
                _, _, result = verify.read_wav(self.results/'short.wav',2,frames+511)
                mono=[verify.trunc(data[2*i]+data[2*i+1],2) for i in range(frames)]
                ears=[verify.fir(mono, ear) for ear in h]
                ref=[ears[ear][i] for i in range(frames+511) for ear in range(2)]
                self.assertLessEqual(max(abs(a-b) for a,b in zip(ref,result)),2)
    def test_riff_bounds_and_truncation(self):
        raw=(self.fixtures/'input.wav').read_bytes()
        trailing=bytearray(raw+b'JUNK'+struct.pack('<I',8)+b'abcdefgh')
        struct.pack_into('<I',trailing,4,len(trailing)-8)
        (self.fixtures/'trailing.wav').write_bytes(trailing)
        p=self.run_app(self.file_args('trailing.wav','trailing.wav'))
        self.assertEqual(p.returncode,0,p.stdout+p.stderr)
        verify.read_wav(self.results/'trailing.wav',2,4608)
        (self.fixtures/'truncated.wav').write_bytes(raw[:-3])
        p=self.run_app(self.file_args('truncated.wav','truncated.wav'))
        self.assertNotEqual(p.returncode,0)
        self.assertIn('truncated WAV',p.stdout)
        self.assertNotIn('finite tail=',p.stdout)
    def test_runtime_coefficients_and_reject_malformed_hrir(self):
        root=self.directory/'hrir'
        (root/'elev0').mkdir(parents=True,exist_ok=True)
        for ear in ['L','R']:
            shutil.copy2(self.root/'elev0'/('%s0e000a.wav'%ear),root/'elev0')
        p=self.run_app(self.file_args(output='original.wav'),root=root)
        self.assertEqual(p.returncode,0,p.stdout+p.stderr)
        path=root/'elev0/L0e000a.wav'
        raw=bytearray(path.read_bytes())
        # Use wave to locate/replace coefficients without assuming source header layout.
        import wave
        with wave.open(str(path),'wb') as w:
            w.setparams((1,2,44100,0,'NONE','')); w.writeframes(struct.pack('<512h',*([0]*512)))
        p=self.run_app(self.file_args(output='changed.wav'),root=root)
        self.assertEqual(p.returncode,0,p.stdout+p.stderr)
        self.assertNotEqual((self.results/'original.wav').read_bytes(),(self.results/'changed.wav').read_bytes())
        path.write_bytes(raw[:-1])
        p=self.run_app(self.file_args(),root=root)
        self.assertNotEqual(p.returncode,0)
        self.assertNotIn('RPE configured:',p.stdout)
    def test_same_file_is_rejected(self):
        path=self.fixtures/'input.wav'
        original=path.read_bytes()
        p=self.run_app(['file','--input',path,'--output',path,'--algo','spatial','--elevation','0','--azimuth','0'])
        self.assertNotEqual(p.returncode,0)
        self.assertEqual(path.read_bytes(),original)
    def test_compare_negative_controls(self):
        for name, *_ in verify.CASES:
            shutil.copy2(self.fixtures/(name+'-reference.wav'),self.results/(name+'.wav'))
        with contextlib.redirect_stdout(io.StringIO()): self.assertTrue(verify.compare(self.fixtures,self.results,None))
        path=self.results/(verify.CASES[0][0]+'.wav')
        _,_,data=verify.read_wav(path)
        verify.write_wav(path,data[:-2]); self.assertFalse(self.quiet_compare())
        verify.write_wav(path,[*data,0,0]); self.assertFalse(self.quiet_compare())
        data[-1]=30000 if data[-1] < 0 else -30000
        verify.write_wav(path,data); self.assertFalse(self.quiet_compare())
    def quiet_compare(self):
        with contextlib.redirect_stdout(io.StringIO()):
            return verify.compare(self.fixtures,self.results,None)
    def test_core_all_directions_and_validation(self):
        binary=BUILD/('core_test.exe' if os.name=='nt' else 'core_test')
        sources=['tests/rpe/core_test.c','host/rpe/hrirLoader.c','host/rpe/hrirCatalog.c','host/audio/audioWav.c',
                 'dsp/rpe/RpeSpatial.c','dsp/dsp_spatial.c','dsp/dsp_room.c', 'dsp/dsp_motion.c']
        subprocess.run([os.environ.get('CC','gcc'),'-std=c99','-O2','-Wall','-Wextra','-Werror',
                        '-DEX04_EXTERNAL_HRIR',*[str(ROOT/s) for s in sources],'-lm','-o',str(binary)],check=True)
        subprocess.run([str(binary),str(self.root)],check=True,timeout=60)

    def test_multi_hrir_ku100_and_heterogeneous_grid(self):
        hrir_parent = ROOT / 'assets/hrir'
        p = self.run_app(['hrir-sets'], root=hrir_parent)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        lines = [line.strip() for line in p.stdout.splitlines()]
        self.assertIn('mit_kemar', lines)
        self.assertIn('ku100', lines)

        p = self.run_app(['directions', '--hrir', 'ku100'], root=hrir_parent)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assertIn('HRIR directions: 578', p.stdout)
        self.assertIn('-75 0 5400', p.stdout)
        self.assertNotIn('-40 45 18045', p.stdout)

        # KU100-only elevation (-75, 0) renders offline to exact Q15 reference.
        out_ku = self.results / 'ku100-neg75.wav'
        p = self.run_app(['file', '--hrir', 'ku100', '--input', self.fixtures / 'input.wav',
                          '--output', out_ku, '--algo', 'spatial', '--elevation', '-75', '--azimuth', '0'],
                         root=hrir_parent)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        _, _, src = verify.read_wav(self.fixtures / 'input.wav')
        mono = [verify.trunc(src[2 * i] + src[2 * i + 1], 2) for i in range(len(src) // 2)]
        h_ku = verify.pair(hrir_parent / 'ku100', (-75, 0))
        ears = [verify.fir(mono, ear) for ear in h_ku]
        expected = [ears[ear][i] for i in range(len(mono) + 511) for ear in range(2)]
        _, _, actual = verify.read_wav(out_ku, 2, len(mono) + 511)
        self.assertEqual(max(abs(a - b) for a, b in zip(expected, actual)), 0)

        # Cross-set direction isolation & invalid set name rejection.
        for bad_args in [
            ['file', '--hrir', 'mit_kemar', '--input', self.fixtures / 'input.wav', '--algo', 'spatial', '--elevation', '-75', '--azimuth', '0'],
            ['file', '--hrir', 'ku100', '--input', self.fixtures / 'input.wav', '--algo', 'spatial', '--elevation', '-40', '--azimuth', '45'],
            ['file', '--hrir', '../etc', '--input', self.fixtures / 'input.wav', '--algo', 'passthrough'],
            ['file', '--hrir', 'nonexistent', '--input', self.fixtures / 'input.wav', '--algo', 'passthrough'],
        ]:
            with self.subTest(bad_args=bad_args):
                p = self.run_app(bad_args, root=hrir_parent)
                self.assertNotEqual(p.returncode, 0, p.stdout + p.stderr)

        # Non-5-degree horizontal grid fallback interpolation for motion bank.
        sparse = self.directory / 'sparse_hrir'
        for el in (-45, 0, 45):
            (sparse / ('elev%d' % el)).mkdir(parents=True, exist_ok=True)
            for az in range(0, 360, 15):
                for ear in ('L', 'R'):
                    name = '%s%de%03da.wav' % (ear, el, az)
                    shutil.copy2(hrir_parent / 'ku100' / ('elev%d' % el) / name,
                                 sparse / ('elev%d' % el) / name)
        catalog_lines = ['%d %d %d\n' % (el, az, 360 * (el + 90) + az)
                         for el in (-45, 0, 45) for az in range(0, 360, 15)]
        (sparse / 'catalog.txt').write_text(''.join(catalog_lines))
        p = self.run_app(['file', '--input', self.fixtures / 'input.wav',
                          '--output', self.results / 'sparse-motion.wav',
                          '--algo', 'motion', '--trajectory', 'circle', '--period-ms', '4000'],
                         root=sparse)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
if __name__=='__main__': unittest.main(verbosity=2)
