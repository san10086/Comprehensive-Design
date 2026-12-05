"""Execute manual route scripts with board commands/filesystem mocked."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from build_tests import ROOT, BUILD


@unittest.skipUnless(os.name == 'posix', 'requires POSIX shell')
class StereoRoutesTest(unittest.TestCase):
    def setUp(self):
        BUILD.mkdir(parents=True, exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(dir=BUILD, prefix='routes-')
        self.root = Path(self.temp.name)
        self.log = self.root/'commands.log'
        self.driver = self.root/'driver.sh'
        source = (ROOT/'tools/rpe/audio-output-p4.sh').read_text()
        source = source.replace('/home/root/ex04_syslink_dsp/release', self.root.as_posix())
        source = source.replace('/usr/sbin/alsactl', 'mock_alsactl')
        source = source.replace('/proc/asound/card*/pcm*/sub*/status',
                                str(self.root/'proc/card*/pcm*/sub*/status'))
        source = source.replace('/etc/asound.state', str(self.root/'boot.state'))
        mocks = '''
amixer() {
    printf 'amixer %s\\n' "$*" >> "$EX04_ROUTE_LOG"
    [ "$*" != "${EX04_ROUTE_FAIL:-never}" ]
}
mock_alsactl() {
    printf 'alsactl %s\\n' "$*" >> "$EX04_ROUTE_LOG"
    [ "$3" != store ] || printf 'saved runtime state\\n' > "$2"
}
'''
        self.driver.write_text(mocks + source)
        self.env = dict(os.environ, EX04_ROUTE_LOG=str(self.log))
        (self.root/'boot.state').write_text('original boot state')

    def tearDown(self):
        self.temp.cleanup()

    def run_script(self, action, name, **extra):
        p = subprocess.run(['sh', str(self.driver), action, name], cwd=self.root,
                           env=dict(self.env, **extra), capture_output=True, text=True, timeout=4)
        log = self.log.read_text() if self.log.exists() else ''
        return p, log

    def test_apply_order_capture_untouched_restore_and_no_persistence(self):
        p, log = self.run_script('apply', 'p4-ok')
        self.assertEqual(p.returncode, 0, p.stdout+p.stderr)
        self.assertIn('P4_APPLIED_NOT_PERSISTED', p.stdout)
        self.assertNotIn('PGA', log)
        self.assertNotIn('HP DAC Playback Volume', log)
        for side, dac in [('Left', 'DACR1'), ('Right', 'DACL1')]:
            self.assertLess(log.index('%s HP Mixer %s Playback Volume 71' % (side, dac)),
                            log.index('%s HP Mixer %s Switch on' % (side, dac)))
        self.assertNotIn('before.state restore', log)
        self.assertEqual((self.root/'boot.state').read_text(), 'original boot state')
        self.assertEqual((self.root/'p4-ok/boot-before.state').read_text(), 'original boot state')
        self.assertNotIn('boot.state store', log)
        p, log = self.run_script('restore', 'p4-ok')
        self.assertEqual(p.returncode, 0, p.stdout+p.stderr)
        self.assertIn('before.state restore', log)
        p, _ = self.run_script('apply', 'p4-ok')
        self.assertNotEqual(p.returncode, 0)

    def test_failed_apply_restores_before_state(self):
        p, log = self.run_script('apply', 'p4-failed',
            EX04_ROUTE_FAIL='cset name=Right HP Mixer DACL1 Switch on')
        self.assertNotEqual(p.returncode, 0)
        self.assertIn('before.state restore', log)
        self.assertNotIn('P4_APPLIED_NOT_PERSISTED', p.stdout)

    def test_active_audio_and_lock_reject_before_mutation(self):
        status = self.root/'proc/card0/pcm0p/sub0/status'
        status.parent.mkdir(parents=True); status.write_text('state: RUNNING\n')
        p, log = self.run_script('apply', 'busy')
        self.assertNotEqual(p.returncode, 0); self.assertEqual(log, '')
        status.write_text('closed\n'); (self.root/'.rpe-run.lock').mkdir()
        p, log = self.run_script('apply', 'locked')
        self.assertNotEqual(p.returncode, 0); self.assertEqual(log, '')

    def test_capture_maintenance_disables_cross_routes_first(self):
        source = (ROOT/'tools/rpe/audio-input-p2.sh').read_text()
        self.driver.write_text('amixer() { printf "%s\\n" "$*" >> "$EX04_ROUTE_LOG"; }\n'+source)
        p = subprocess.run(['sh', str(self.driver)], env=self.env, capture_output=True, text=True)
        self.assertEqual(p.returncode, 0, p.stdout+p.stderr)
        log = self.log.read_text()
        self.assertLess(log.index('Left PGA Mixer Line1R Switch off'),
                        log.index('Left PGA Mixer Line1L Switch on'))
        self.assertLess(log.index('Right PGA Mixer Line1L Switch off'),
                        log.index('Right PGA Mixer Line1R Switch on'))
        self.assertNotIn('HP Mixer', log)


if __name__ == '__main__':
    unittest.main()
