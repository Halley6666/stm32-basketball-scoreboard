"""Run the original Score16 R4 tests from a clean checkout. No device is flashed."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

PROJECT = Path(__file__).resolve().parent / 'Score16_R4'
PYTHON = [sys.executable, '-B']
EXTRA = [
    ('simulation HEX', 'run_hex.py', 'Build/Score16.hex'),
    ('board HEX', 'run_hex.py', 'Build/Score16_Board.hex'),
    ('LCD diagnostic', 'check_lcd.py'),
    ('simulation edge cases', 'r4_extra.py', 'Build/Score16.hex'),
    ('key diagnostic', 'check_keys.py'),
    ('pin trace', 'pin_trace.py', 'Build/Score16.hex'),
]


def run(*command):
    subprocess.run(command, cwd=PROJECT, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--full', action='store_true', help='also emulate the bundled HEX files')
    parser.add_argument('--cc', default=os.environ.get('CC', 'gcc'), help='GCC or Clang executable')
    args = parser.parse_args()
    if not __debug__ or os.environ.get('PYTHONOPTIMIZE'):
        parser.error('Run without -O and unset PYTHONOPTIMIZE. Tests depend on assertions.')
    cc = shutil.which(args.cc)
    if cc is None:
        parser.error('No C compiler found. Install GCC or use --cc clang.')
    if args.full:
        import importlib.util
        if any(importlib.util.find_spec(mod) is None for mod in ('intelhex', 'unicorn')):
            parser.error('Install the optional packages with python -m pip install -r requirements-test.txt')
    total = 2 + (len(EXTRA) if args.full else 0)
    print(f'[1/{total}] Keil paths, HEX checksums and Proteus connections', flush=True)
    run(*PYTHON, 'Tests/check_project.py')
    print(f'[2/{total}] Native C scoreboard rules', flush=True)
    with tempfile.TemporaryDirectory(prefix='score16-') as temp:
        exe = Path(temp) / ('test_score.exe' if os.name == 'nt' else 'test_score')
        run(str(Path(cc).resolve()), '-std=c99', '-O2', '-IFirmware', 'Firmware/score.c',
            'Tests/test_score.c', '-o', str(exe))
        run(str(exe))
    if args.full:
        for index, (name, script, *params) in enumerate(EXTRA, 3):
            print(f'[{index}/{total}] {name}', flush=True)
            run(*PYTHON, 'Tests/' + script, *params)
    print(f'PASS {total}/{total} host checks. No physical hardware or Proteus runtime used.')


if __name__ == '__main__':
    main()
