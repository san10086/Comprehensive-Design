"""Run current C tests and save a compact, evidence-backed presentation log."""
import argparse
from datetime import datetime, timezone
import hashlib
from pathlib import Path
import platform
import struct
import subprocess
import sys
import tempfile
import wave

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
HRIR = ROOT / "assets/hrir/original"


def executable(name):
    path = HERE / (name + (".exe" if sys.platform == "win32" else ""))
    if not path.is_file():
        raise RuntimeError("Missing executable; run make test-report first: " + str(path))
    return path


def fields(line):
    return dict(item.split("=", 1) for item in line.split()[1:])


def check_stream(record):
    n = int(record["input_frames"])
    out = int(record["output_frames"])
    tail = int(record["tail_frames"])
    samples = int(record["compared_samples"])
    if tail != 511 or out != n + tail or samples != 2 * out:
        raise RuntimeError("Output length or full-comparison count mismatch: " + str(record))


def write_wav(path, samples):
    with wave.open(str(path), "wb") as wav:
        wav.setparams((2, 2, 44100, 0, "NONE", "not compressed"))
        wav.writeframes(struct.pack("<" + "h" * len(samples), *samples))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path,
                        default=HERE / "build-verification/convolution-report")
    args = parser.parse_args()
    out = args.output_dir.resolve()
    out.mkdir(parents=True, exist_ok=True)
    started = datetime.now(timezone.utc).isoformat(timespec="seconds")
    raw = ["Started UTC: " + started]
    summary = ["Q15 FIR numerical validation",
               "Environment: %s / %s; native C tests, synthetic input" %
               (platform.system(), platform.machine())]
    (out / "summary.log").write_text("RUNNING " + started + "\n", encoding="utf-8")

    def run(argv, expected=0):
        argv = [str(item) for item in argv]
        result = subprocess.run(argv, cwd=HERE, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True,
                                encoding="utf-8", errors="replace")
        raw.extend(["$ " + subprocess.list2cmdline(argv), result.stdout.rstrip(),
                    "EXIT: " + str(result.returncode), ""])
        if result.returncode != expected:
            raise RuntimeError("Unexpected exit code %d, expected %d:\n%s" %
                               (result.returncode, expected, result.stdout))
        return result.stdout

    try:
        q15 = executable("spatial_q15")
        fir = executable("dsp_spatial_selftest")
        for path in (q15, fir, ROOT / "dsp/dsp_spatial.c", HERE / "spatial_fir.c"):
            raw.append("SHA256 %s %s" % (hashlib.sha256(path.read_bytes()).hexdigest(), path))
        q15_records = []
        for direction in ("40e045", "60e250"):
            text = run([q15, "selftest", HRIR / ("L" + direction + "a.wav"),
                        HRIR / ("R" + direction + "a.wav")])
            matches = [fields(line) for line in text.splitlines() if line.startswith("CONV_Q15 ")]
            if len(matches) != 1 or int(matches[0]["max_error_lsb"]) != 0:
                raise RuntimeError("Missing or non-exact Q15 report: " + direction)
            check_stream(matches[0])
            q15_records.append(matches[0])

        text = run([fir, HRIR / "L40e045a.wav", HRIR / "R40e045a.wav",
                    HRIR / "L60e250a.wav", HRIR / "R60e250a.wav"])
        fir_records = [fields(line) for line in text.splitlines() if line.startswith("CONV_FIR ")]
        if len(fir_records) != 2:
            raise RuntimeError("Expected two FIR direction reports")
        if [int(record["direction"]) for record in fir_records] != [46845, 54250]:
            raise RuntimeError("Unexpected FIR direction order")
        for record in fir_records:
            check_stream(record)
            if int(record["max_error_lsb"]) != max(int(record["body_max_lsb"]), int(record["tail_max_lsb"])):
                raise RuntimeError("Inconsistent FIR body/tail error report")
            if int(record["max_error_lsb"]) > int(record["tolerance_lsb"]):
                raise RuntimeError("FIR error exceeds tolerance")
        for record in q15_records + fir_records:
            if record["blocks"] != "1,17,511,1024,73" or record["input_frames"] != "4097":
                raise RuntimeError("Inconsistent test input or block schedule")

        # Negative controls: refuse common-prefix comparisons and detect a
        # mismatch at the very last sample rather than silently dropping it.
        with tempfile.TemporaryDirectory(prefix="compare-guards-", dir=out) as tmp:
            base, extra, changed = [Path(tmp) / name for name in ("base.wav", "extra.wav", "changed.wav")]
            write_wav(base, [0] * 8)
            write_wav(extra, [0] * 10)
            write_wav(changed, [0] * 7 + [3])
            for actual, expected in ((extra, base), (base, extra)):
                if "format/length mismatch" not in run([q15, "compare", actual, expected, "0"], 1):
                    raise RuntimeError("Length guard did not report mismatch")
            last = run([q15, "compare", changed, base, "2"], 2)
            if "compare FAIL" not in last or "over tolerance (2) : 1" not in last:
                raise RuntimeError("Last-sample corruption was not detected")

        record = q15_records[0]
        config = fir_records[0]
        summary.extend([
            "Format: %s Hz; binaural PCM16 output; HRIR=%s; C674x Q15 FIR" %
            (config["sample_rate"], config["hrir_length"]),
            "Blocks: 1,17,511,1024,73 frames (fixed-seed variable blocks)",
            "Length: input=%s + tail=%s = output=%s frames [PASS]" %
            (record["input_frames"], record["tail_frames"], record["output_frames"]),
            "Full comparison: %s interleaved samples (both ears + full tail)" % record["compared_samples"],
            "Impulse: natural HRIR order / Q15 quantization [PASS]",
            "Q15 vs direct: 40e045 / 60e250, max error=0 LSB [PASS]",
        ])
        for label, record in zip(("40e045", "60e250"), fir_records):
            summary.append("FIR %s: body=%s, tail=%s, max=%s LSB (limit %s) [PASS]" %
                           (label, record["body_max_lsb"], record["tail_max_lsb"],
                            record["max_error_lsb"], record["tolerance_lsb"]))
        summary.extend([
            "Length guard: extra / truncated frame rejected [PASS]",
            "Full-length guard: last-sample corruption detected [PASS]",
            "Dual / saturation / streaming selftests [PASS]",
            "ALL CHECKS PASS; numerical evidence only, not board playback",
        ])
        status = 0
    except (OSError, RuntimeError, ValueError, KeyError) as error:
        summary.append("RESULT FAIL: " + str(error))
        raw.append("RESULT FAIL: " + str(error))
        status = 1
    (out / "commands.log").write_text("\n".join(raw) + "\n", encoding="utf-8")
    (out / "summary.log").write_text("\n".join(summary) + "\n", encoding="utf-8")
    print("\n".join(summary))
    print("Evidence: " + str(out))
    return status


if __name__ == "__main__":
    raise SystemExit(main())
