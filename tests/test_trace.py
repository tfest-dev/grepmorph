"""Driver failure paths without a Ghidra installation."""
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile
import unittest

DRIVER = Path(__file__).resolve().parents[1] / 'trace' / 'grepmorph-trace'
CORE = sys.argv.pop(1)


class Trace(unittest.TestCase):
    def test_failures(self):
        with tempfile.TemporaryDirectory() as root:
            folder = Path(root)
            image = folder / 'test ; $(false).exe'
            image.write_bytes(b'|same|same|')
            backend = folder / 'headless'
            def fails(expected, *args):
                p = subprocess.run([sys.executable, DRIVER, image, '--backend', backend,
                                    '--grepmorph', CORE, *args], capture_output=True, timeout=6)
                self.assertNotEqual(p.returncode, 0)
                self.assertIn(expected, p.stderr.decode())
                self.assertNotIn(b'Traceback', p.stderr)
                self.assertEqual(image.read_bytes(), b'|same|same|')
            fails('missing', '--rva', '0')
            fails('together', '--runtime', '0x402000')
            fails('precedes', '--runtime', '1', '--load-base', '2')
            fails('address', '--va', '0x100000000')
            fails('expected decimal', '--rva', '3x')
            backend.write_text('#!/bin/sh\nexit 8\n')
            backend.chmod(0o700)
            fails('outside input', '--file-offset', '90')
            fails('absent', '--value', 'missing')
            fails('multiple hits', '--value', 'same')
            fails('status 8', '--value', 'same', '--match', '2')
            backend.write_text('#!/bin/sh\necho INVALID >result.json\n')
            fails('Expecting value', '--va', '0')
            backend.write_text('#!/bin/sh\nsleep 10\n')
            fails('timeout', '--rva', '0', '--timeout', '1')

    def test_validation(self):
        report = runpy.run_path(str(DRIVER))['report']
        record = dict(schema='grepmorph.trace.v1', sha256='digest', kind='rva', value=2,
                      status='ok', base=100, va=102, file=1, limited=False, lines=['ok'])
        for change in (dict(sha256='other'), dict(va=101), dict(lines=[{}]), dict(file=8)):
            with self.assertRaises(ValueError):
                report({**record, **change}, 'digest', 'rva', 2, 8)


if __name__ == '__main__':
    unittest.main()
