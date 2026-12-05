#!/usr/bin/env python3
"""Native geometry/streaming regression; does not validate TI ABI or listening."""
import os
from pathlib import Path
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[2]
BUILD = Path(os.environ.get('EX04_TEST_BUILD', str(ROOT / 'tests/rpe/build')))

class MotionTest(unittest.TestCase):
    def test_geometry_streaming_wire_and_options(self):
        BUILD.mkdir(parents=True, exist_ok=True)
        binary = BUILD / ('motion_test.exe' if os.name == 'nt' else 'motion_test')
        subprocess.run([os.environ.get('CC', 'gcc'), '-std=c99', '-O2', '-Wall', '-Wextra', '-Werror',
                        str(ROOT / 'tests/rpe/motion_test.c'), str(ROOT / 'dsp/dsp_motion.c'),
                        '-lm', '-o', str(binary)], check=True)
        result = subprocess.run([str(binary)], check=True, capture_output=True, text=True)
        self.assertIn('MOTION_ECCENTRIC_PASS', result.stdout)
        print(result.stdout.strip())

if __name__ == '__main__':
    unittest.main()
