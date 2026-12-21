# RPE offline and realtime regression

## Unified spatial controls and removed speed mode (2026-12-10)

`test_rpe.py` rejects all removed speed and legacy fixed-direction aliases in smoke/file/audio commands;
`core_test.c` rejects retired modes 2, 3, 4, 5, 6, 7, 8 and 9 in the HRIR loader and checksummed DSP
configuration. Qt tests cover the two spatial choices with integrated room and
distance controls, file mapping to `room`/`room-dual`, engine modes 12/13 and
configuration acknowledgements. Legacy CLI spatial modes remain numerical
reference paths; use `test_room.py` for the renderer selected by the unified UI.
Native regressions do not establish SDK/ABI or board acceptance.

## Fixed 3-D circles (2026-12-04)

`python3 tests/rpe/test_motion3d.py` checks the actual geometry, real HRIR bilinear interpolation and cardinal directions, 120-node bank, complete-circle partition invariance, history preservation, paused/interrupted crossfades, restart and rejection of v4. Current wire version is v5, configuration remains 4204 bytes, bank is 245780 bytes and native renderer is 392528 bytes (384 KiB limit).
`EngineTest.test_fixed_three_dimensional_control_and_arguments`, Qt `fixedThreeDimensionalArgumentsAndAcknowledgement` and `fixedThreeDimensionalControls` cover engine controls, canonical parameters and the simplified UI. Target SDK/ABI, performance and listening remain separate checks.

## Eccentric circle regression (2026-12-04)

Run `python3 tests/rpe/test_motion.py` for production trajectory geometry, size bounds, rotation, zero offset, block partitioning, pause/edit/restart and rejection of obsolete wire versions.
The `test_eccentric_*` cases in `test_engine.py` cover mocked control/state, CLI validation, audio-to-engine forwarding and actual offline PCM output changes. Qt cases `eccentricMotionConfigurationAndAcknowledgement` and `eccentricCircleControls` cover parameter round-trip and size limits. These targeted checks do not validate TI ABI, board performance or listening.

## Capture mapping regression (2026-12-03)

`EX04_TEST_BUILD=$(mktemp -d /tmp/ex04-rpe-tests.XXXXXX) python3 -m unittest discover -s tests/rpe -p 'test_*.py' -v` also covers capture
mapping. `test_capture_map.py` verifies DM8168/X86 defaults, overrides, invalid
preflight, GNU90 compilation, PCM16 extremes, short blocks and real main callbacks
for recording and the legacy realtime pipeline. Engine and POSIX tests verify
mapped waveform input/output, including the production ALSA adapter and sockets.
Existing tests that assert raw mock channels explicitly set `EX04_CAPTURE_SWAP=0`;
new cases independently verify the default enabled behavior. These are local
tests, not SDK ABI, hardware routing, listening or long-run acceptance. See
[the board runbook](../../docs/new/P2_P4左右映射校正.md).
Use a fresh build directory for each full run: the room reference generator
deliberately refuses to overwrite earlier evidence. `test_stereo_routes.py`
executes manual maintenance scripts with mocked board commands/filesystem and
checks gain order, rollback, device-busy rejection and capture routing.

Run from the repository root:

```sh
python3 tests/rpe/test_rpe.py
python3 tests/rpe/test_room.py
python3 tests/rpe/test_engine.py
python3 tests/rpe/test_engine_posix.py
python3 tests/rpe/test_scripts.py
python3 tests/rpe/test_make_entry.py
# or: make rpe-test PYTHON=python3
```

Requires GCC and Python 3.9+. Shell lifecycle tests require Bash (`BASH` may
specify its executable). Build artifacts and temporary fixtures stay in ignored
`tests/rpe/build/`.
Set `EX04_TEST_BUILD` to a fresh directory if the default belongs to another
local environment. Do not run concurrent test builds into the same directory.

`test_engine.py` exercises the actual realtime event loop, RPE client and Q15 FIR
with a scripted platform I/O seam: block-boundary configuration and transition,
missing HRIR, busy/canceled requests, stale sessions, short reads/partial writes,
bounded overload, slow waves, xruns, device/no-progress errors and a hung RPE call.
`test_engine_posix.py` runs on Linux with production Unix sockets, I/O and CLI
helpers, mocking only ALSA and TI. It saturates an actual receive queue and
checks socket ownership/cleanup, mode changes and waveform content.
The mock ALSA declarations are a test boundary, not evidence of target ABI.
See [task two deployment and acceptance](../../docs/new/任务二_实时音频引擎部署与测试.md).

`test_rpe.py` compiles the actual host main, RPE client, HRIR WAV reader,
ISPHDEC1 codec and production Q15 FIR with minimal transport/ALSA mocks. It checks
runtime HRIR, six independent Q15 references, short files and complete tails,
malformed packets, reset and isolated instances, 14 failure cases and cleanup,
input-file protection, and comparison negative controls. The core test loads all
710 directions. No fake backend output is substituted for the production DSP.

`test_scripts.py` uses a deliberately minimal SDK directory to check source
preparation and unchanged originals. It does not cross-compile that directory.
Shell shims check firmware runner exit/cleanup; an invalid Windows executable
must be rejected by release staging. It also verifies SHA256/MD5 manifests,
installation with existing GUI files, corruption rejection, and MD5-only target
checksums.

These tests do **not** verify TI ABI, actual cache maintenance, firmware loader,
Linux signals, target performance, or audio hardware. See
[offline implementation and evidence](../../docs/new/任务一_RPE离线渲染实施与验收.md)
and actual local evidence（本机维护源：`docs/evidence/rpe-offline-2026-11-30/README.md`，未随仓库附带）.

`test_room.py` compares the production room core/codec/file CLI with an independent
double-precision reference (4 LSB), measures low-frequency decay and distance cues,
and checks source isolation, headroom, transitions, variable blocks and finite tails.
`tools/rpe/room_acceptance.py` creates reference/listening fixtures and compares
board WAVs. See [room implementation and manual acceptance](../../docs/new/距离与房间感模拟_实现与验收.md)
and [the room control supplement](../../host/engine/ROOM_PROTOCOL.md).
