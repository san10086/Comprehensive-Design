"""Capture boundary tests using production callbacks and independently known PCM."""
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import wave
from build_tests import build, BUILD, ROOT


class CaptureMapTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = build()
        cls.probes = {}
        for platform in ['DM8168', 'X86']:
            binary = BUILD / ('capture_map_' + platform)
            subprocess.run([os.environ.get('CC', 'gcc'), '-std=gnu90', '-O2',
                            '-Wall', '-Wextra', '-Werror', '-DPLATFORM_' + platform,
                            str(ROOT/'tests/rpe/capture_map_probe.c'), '-o', str(binary)], check=True)
            cls.probes[platform] = binary

    def environment(self, setting=None):
        env = dict(os.environ, EX04_HRIR_ROOT=str(ROOT/'assets/hrir/mit_kemar'))
        env.pop('EX04_CAPTURE_SWAP', None)
        if setting is not None:
            env['EX04_CAPTURE_SWAP'] = setting
        return env

    def test_platform_defaults_overrides_and_bounds(self):
        for platform, binary in self.probes.items():
            for setting in [None, '0', '1']:
                p = subprocess.run([str(binary)], env=self.environment(setting),
                                   capture_output=True, text=True, timeout=5)
                self.assertEqual(p.returncode, 0, p.stdout+p.stderr)
                expected = int(platform == 'DM8168') if setting is None else int(setting)
                self.assertIn('swap=%d source=%s' %
                              (expected, 'platform' if setting is None else 'environment'), p.stdout)

    def test_invalid_preflight_before_io_or_dsp(self):
        for setting in ['', '2', '-1', 'true', '01', ' 1']:
            for args in [['record', '--seconds', '1', '--output', 'unused.wav'],
                         ['audio', '1'], ['audio', '--algo', 'room', '--elevation', '0', '--azimuth', '90']]:
                for check in [[], ['--check']]:
                    # This offline test executable has no engine; validate the
                    # room preflight here and exercise live dispatch in EngineTest.
                    if 'room' in args and not check:
                        continue
                    p = subprocess.run([str(self.app), *check, *args], env=self.environment(setting),
                                       capture_output=True, text=True, timeout=5)
                    self.assertNotEqual(p.returncode, 0)
                    self.assertIn('EX04_CAPTURE_SWAP must be 0 or 1', p.stderr)
                    self.assertNotIn('requested record cfg', p.stdout)
                    self.assertNotIn('RPE init:', p.stdout+p.stderr)
                    self.assertNotIn('MOCK_AUDIO', p.stdout)

    def test_record_and_legacy_pipeline_swap_once(self):
        with tempfile.TemporaryDirectory(dir=BUILD) as directory:
            directory = Path(directory)
            pairs = [(100+i, -200-i) for i in range(1045)]
            pairs[0] = (-32768, 32767)
            raw = directory/'capture.pcm'
            raw.write_bytes(struct.pack('<%dh' % (len(pairs)*2), *[x for pair in pairs for x in pair]))
            for mode in ['record', 'audio']:
                for setting in [None, '0', '1']:
                    output = directory/('%s-%s.wav' % (mode, setting))
                    env = self.environment(setting)
                    env['EX04_MOCK_CAPTURE_PCM'] = str(raw)
                    args = [mode, '--seconds', '1', '--output', str(output)]
                    p = subprocess.run([str(self.app), *args], env=env,
                                       capture_output=True, text=True, timeout=8)
                    self.assertEqual(p.returncode, 0, p.stdout+p.stderr)
                    with wave.open(str(output), 'rb') as wav:
                        self.assertEqual(wav.getnframes(), len(pairs))
                        actual = struct.unpack('<%dh' % (len(pairs)*2), wav.readframes(len(pairs)))
                    expected = [x for pair in pairs for x in (pair if setting == '0' else pair[::-1])]
                    self.assertEqual(list(actual), expected)

    def test_offline_ignores_capture_setting(self):
        with tempfile.TemporaryDirectory(dir=BUILD) as directory:
            results = []
            for setting in ['0', '1', 'invalid']:
                output = Path(directory)/(setting+'.wav')
                p = subprocess.run([str(self.app), 'file', '--input', str(ROOT/'tests/spatial/input.wav'),
                                    '--output', str(output), '--algo', 'spatial', '--elevation', '0', '--azimuth', '0'],
                                   env=self.environment(setting), capture_output=True, text=True, timeout=8)
                self.assertEqual(p.returncode, 0, p.stdout+p.stderr)
                self.assertNotIn('CAPTURE_MAPPING', p.stdout)
                results.append(output.read_bytes())
            self.assertEqual(results[0], results[1])
            self.assertEqual(results[0], results[2])


if __name__ == '__main__':
    unittest.main()
