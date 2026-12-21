"""Compile actual RPE host/codec files with PC-only transport/ALSA mocks."""
import os
from pathlib import Path
import subprocess
ROOT = Path(__file__).resolve().parents[2]
BUILD = Path(os.environ.get('EX04_TEST_BUILD', str(ROOT / 'tests/rpe/build')))
HEADERS = ['xdc/std.h', 'ti/Std.h', 'ti/xdais/dm/isphdec1.h',
           'ti/xdais/dm/ispeech1_pcm.h', 'ti/sysbios/hal/Cache.h',
           'ti/syslink/utils/IHeap.h', 'ti/syslink/utils/Memory.h',
           'ti/ipc/SharedRegion.h', 'ti/rpe.h', 'system_init.h']
def build():
    include = BUILD / 'include'
    for name in HEADERS:
        path = include / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text('#include "' + (ROOT / 'tests/rpe/mock_ti.h').as_posix() + '"\n')
    path = include / 'alsa/asoundlib.h'; path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text('typedef int snd_pcm_format_t; typedef int snd_pcm_access_t;\n')
    path = include / 'ti/system_utils.h'
    path.write_text('#include "' + (ROOT / 'tests/rpe/mock_ti.h').as_posix() + '"\n'
                    'int32_t Utils_translateLocalAdrToSystemAdr(Ptr, Ptr *);\n')
    binary = BUILD / ('app_host_mock.exe' if os.name == 'nt' else 'app_host_mock')
    sources = ['host/app/main.c', 'host/rpe/rpeDsp.c', 'host/rpe/hrirLoader.c',
               'host/rpe/hrirCatalog.c', 'host/audio/audioWav.c', 'dsp/rpe/sphdec1_copy.c',
               'dsp/rpe/RpeSpatial.c', 'dsp/dsp_spatial.c', 'dsp/dsp_room.c', 'dsp/dsp_motion.c',
               'tests/rpe/mock_transport.c', 'tests/rpe/mock_audio.c']
    subprocess.run([os.environ.get('CC', 'gcc'), '-std=c99', '-O2', '-Wall',
        '-Wextra', '-Werror', '-DEX04_USE_RPE', '-DEX04_EXTERNAL_HRIR', '-DPLATFORM_DM8168',
        '-I' + str(include), '-I' + str(ROOT),
        *[str(ROOT / s) for s in sources], '-pthread', '-lm', '-o', str(binary)], check=True)
    return binary
if __name__ == '__main__': print(build())
