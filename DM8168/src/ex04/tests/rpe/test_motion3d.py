#!/usr/bin/env python3
"""Production fixed 3-D trajectory/HRIR/DSP tests, native CPU only."""
import os
from pathlib import Path
import subprocess
import unittest
ROOT=Path(__file__).resolve().parents[2]
BUILD=Path(os.environ.get('EX04_TEST_BUILD',str(ROOT/'tests/rpe/build')))
class Motion3dTest(unittest.TestCase):
    def test_geometry_bank_streaming_and_crossfades(self):
        BUILD.mkdir(parents=True,exist_ok=True)
        binary=BUILD/('motion3d_test.exe' if os.name=='nt' else 'motion3d_test')
        sources=['tests/rpe/motion3d_test.c','host/rpe/hrirLoader.c','host/rpe/hrirCatalog.c','host/audio/audioWav.c',
                 'dsp/rpe/RpeSpatial.c','dsp/dsp_spatial.c','dsp/dsp_room.c','dsp/dsp_motion.c']
        subprocess.run([os.environ.get('CC','gcc'),'-std=c99','-O2','-Wall','-Wextra','-Werror',
                        '-DEX04_EXTERNAL_HRIR',*[str(ROOT/s) for s in sources],'-lm','-o',str(binary)],check=True)
        for hrir_set in ('mit_kemar', 'ku100'):
            with self.subTest(hrir_set=hrir_set):
                result=subprocess.run([str(binary),str(ROOT/'assets/hrir'/hrir_set)],capture_output=True,text=True,timeout=45)
                self.assertEqual(result.returncode,0,result.stdout+result.stderr)
                print(hrir_set + ':', result.stdout.strip())
if __name__=='__main__': unittest.main()
