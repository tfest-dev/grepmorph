"""Optional end-to-end test. Compare Ghidra with the linker map and GNU objdump."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
LOG = ROOT / 'examples/lantern.log'
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--backend', type=Path, required=True)
parser.add_argument('--grepmorph', type=Path, required=True)
args = parser.parse_args()


class Workflow(unittest.TestCase):
    def test_lantern(self):
        with tempfile.TemporaryDirectory() as tmp:
            image = Path(tmp) / 'lantern.exe'
            subprocess.run([ROOT / 'examples/build.sh', tmp], check=True)
            original = image.read_bytes()
            subprocess.run([ROOT / 'examples/build.sh', tmp], check=True)
            self.assertEqual(original, image.read_bytes())
            symbols = image.with_suffix('.map').read_text()
            listing = subprocess.check_output(['objdump', '-h', '-d', image], text=True)
            self.assertNotIn('report_colour', listing)

            def symbol(name):
                return int(re.search(rf'_{name}\s+(\w+)', symbols)[1], 16)

            def instruction(operand):
                return int(re.search(r'^\s*([0-9a-f]+):.*' + operand, listing, re.M)[1], 16)

            base = int(re.search(r'Preferred load address is (\w+)', symbols)[1], 16)
            target = symbol('message')
            owner = symbol('report_colour')
            site = instruction(rf'\$0x{target:x}\b')
            call = instruction(rf'call\s+0x{owner:x}\b')
            child = instruction(rf'call\s+0x{symbol("note"):x}\b')
            indirect = instruction(r'call\s+\*')
            self.assertTrue(owner <= site < child < indirect < symbol('start') <= call)
            clue = LOG.read_text().splitlines()[1]
            offset = original.index(clue.encode())
            vma, start = re.search(r'\.rdata\s+\w+\s+(\w+)\s+\w+\s+(\w+)', listing).groups()
            self.assertEqual(target, int(vma, 16) + offset - int(start, 16))

            def trace(*options, fail=False):
                cmd = [ROOT / 'trace/grepmorph-trace', image, '--backend', args.backend,
                       '--grepmorph', args.grepmorph, *options]
                run = subprocess.run(cmd, text=True, capture_output=True, timeout=150)
                self.assertEqual(bool(run.returncode), fail, run.stdout + run.stderr)
                self.assertEqual(image.read_bytes(), original)
                return run.stderr if fail else run.stdout

            def records(*options):
                raw = subprocess.check_output([args.grepmorph, '--json', *options])
                return [json.loads(row) for row in raw.splitlines()]

            word, = records('--convert', '--morph', 'uint16-le', '12000')
            self.assertEqual(word['hex'], 'e02e')
            number, end = records('--hex', word['hex'], image)
            self.assertTrue(end['complete'])
            self.assertEqual(int(number['source_offset'], 16),
                             int(start, 16) + symbol('unrelated_sample_count') - int(vma, 16))
            rule, end = records('--signatures', ROOT / 'examples/lantern.gm', image)
            self.assertTrue(end['complete'])
            self.assertEqual((rule['signature'], rule['view']), ('lantern-message', 'file'))
            self.assertEqual(int(rule['source_offset'], 16), offset)
            self.assertEqual(bytes.fromhex(rule['match_hex']), clue.encode())
            preview = subprocess.check_output([args.grepmorph, '--inspect', '--offset',
                                               rule['source_offset'], '--length', rule['source_length'],
                                               image], text=True)
            self.assertIn(clue, preview)
            direct = trace('--file-offset', rule['source_offset'])
            self.assertIn(f'direct reference to {target:#010x} at {site:#010x}', direct)

            core = subprocess.check_output([args.grepmorph, '--auto', '--context', '8',
                                            clue, image], text=True)
            self.assertIn(f'[{clue}]', core)
            self.assertIn(f'0x{offset:016x}', core)
            self.assertIn('Representation  utf8', core)
            output = trace('--value', clue, '--log', LOG, '--line', '2')
            print(output, flush=True)
            self.assertIn(hashlib.sha256(original).hexdigest(), output)
            self.assertIn(f'File offset {offset:#x}  RVA {target-base:#x}  static VA {target:#x}', output)
            self.assertIn(f'direct reference to {target:#010x} at {site:#010x}', output)
            self.assertIn(f'Function {owner:#010x}', output)
            self.assertIn(f'Caller {symbol("start"):#010x}', output)
            self.assertIn(f'at {call:#010x} -> {owner:#010x}', output)
            self.assertIn(f'Callee {symbol("note"):#010x}', output)
            self.assertIn(f'at {child:#010x} -> {symbol("note"):#010x}', output)
            self.assertIn(f'{child:#010x}  CALL', output)
            self.assertIn(f'Unresolved call at {indirect:#010x}', output)

            interior = trace('--file-offset', hex(offset + 8))
            self.assertIn(f'No direct references discovered to {target + 8:#010x}', interior)
            self.assertIn(f'containing object reference to {target:#010x} at {site:#010x}', interior)
            relocated = 0x650000
            runtime = trace('--runtime', hex(relocated + site - base), '--load-base', hex(relocated))
            self.assertIn(f'static VA {site:#x}', runtime)
            self.assertIn(f'Containing function {owner:#010x}', runtime)
            self.assertIn('No direct references discovered', trace('--rva', hex(symbol('spare') - base)))
            overlay = original.index(b'Outside the mapped image')
            self.assertIn('unmapped file offset', trace('--file-offset', str(overlay), fail=True))
            self.assertIn('multiple hits', trace('--value', 'swatch', fail=True))
            self.assertIn('absent', trace('--value', 'midnight', fail=True))
            self.assertIn('address', trace('--va', '-1', fail=True))
            self.assertIn('missing', trace('--backend', Path(tmp) / 'missing', '--rva', '0', fail=True))


if __name__ == '__main__':
    unittest.main(argv=['workflow'])
