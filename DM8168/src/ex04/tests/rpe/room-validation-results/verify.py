"""Use the repository comparator; also verify the two archived CSV files."""
import contextlib
import csv
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import shutil

BASE = Path(__file__).resolve().parent
TOOLS = BASE.parents[2] / 'tools' / 'rpe'
if not (TOOLS / 'room_acceptance.py').is_file():
    sys.exit('Run from a full ex04 checkout: tests/rpe/room-validation-results/verify.py')
sys.path.insert(0, str(TOOLS))
import room_acceptance


def main():
    if len(sys.argv) > 2:
        sys.exit('Usage: python3 verify.py [new-board-directory]')
    fixtures = BASE / 'fixtures'
    results = BASE / 'results'
    archived = len(sys.argv) == 1
    board = results / 'board' if archived else Path(sys.argv[1])
    manifest = json.loads((fixtures / 'room-cases.json').read_text())
    if hashlib.sha256((fixtures / 'numeric.wav').read_bytes()).hexdigest() != manifest['input_sha256']:
        sys.exit('Input mismatch')
    names = [case['name'] for case in manifest['cases']]
    if len(set(names)) != 8 or names != [case[0] for case in room_acceptance.CASES]:
        sys.exit('Case list mismatch')
    with tempfile.TemporaryDirectory() as tmp:
        # The repository comparator expects the manifest beside the references.
        stage = Path(tmp)
        shutil.copyfile(str(fixtures / 'room-cases.json'), str(stage / 'room-cases.json'))
        for name in names:
            wav = name + '-reference.wav'
            shutil.copyfile(str(fixtures / 'reference' / wav), str(stage / wav))
        report = stage / 'check.json'
        with contextlib.redirect_stdout(io.StringIO()):
            ok = room_acceptance.compare(stage, board, report)
        rows = json.loads(report.read_text())['cases']
    for row in rows:
        print(row['case'], row.get('error', str(row.get('max_error_lsb')) + ' LSB'),
              'PASS' if row['passed'] else 'FAIL')
    if not ok:
        sys.exit('Numerical check failed')
    if archived:
        for name in ('pc_errors.csv', 'board_errors.csv'):
            with (results / name).open(newline='') as stream:
                records = list(csv.DictReader(stream))
            if len(records) != len(rows):
                sys.exit(name + ': unexpected row count')
            for measured, saved in zip(rows, records):
                for field in ('case', 'frames', 'sha256', 'max_error_lsb', 'tolerance_lsb', 'passed'):
                    if str(measured[field]) != saved[field]:
                        sys.exit('{}: {} mismatch for {}'.format(name, field, measured['case']))
    print('ROOM_BOARD_OK cases=8 max={} LSB'.format(max(r['max_error_lsb'] for r in rows)))


if __name__ == '__main__':
    main()
