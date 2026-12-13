"""Black-box checks with independent fixture encoders."""
import base64
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

PROGRAM = sys.argv.pop(1)
CASE = sys.argv.pop(1)


class Acceptance(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.file = Path(folder.name) / 'test data.bin'

    def invoke(self, *args, code=0):
        p = subprocess.run([PROGRAM, *args, self.file], capture_output=True, timeout=10)
        self.assertEqual(p.returncode, code, (args, p.stderr, p.stdout[:500]))
        return p.stdout.decode('utf-8')

    def records(self, *args, code=0):
        rows = [json.loads(line) for line in self.invoke('--json', *args, code=code).splitlines()]
        self.assertEqual(rows[-1]['type'], 'summary')
        self.assertEqual(int(rows[-1]['matches']), len(rows) - 1)
        self.assertEqual(rows[-1]['exit_code'], code)
        return rows

    def signatures(self):
        database = self.file.with_suffix('.gm')
        rules = ('--signatures', database)
        source = r'test "clue" \ log'
        database.write_bytes(('# comment\r\n\r\n'
                              'fixed|format|0x10000|4|41 42|fixture\r\n'
                              f'pair|data|*|1|4142|{source}\r\n'
                              'triple|algorithm|*|2|414241|fixture\r\n'
                              'tail|data|*|1|42|end').encode())
        data = b'!' * 65534 + b'ABAB'
        self.file.write_bytes(data)
        *rows, end = self.records(*rules)
        self.assertEqual([(int(r['source_offset'], 16), r['signature']) for r in rows],
                         [(65534, 'pair'), (65534, 'triple'), (65535, 'tail'),
                          (65536, 'fixed'), (65536, 'pair'), (65537, 'tail')])
        self.assertTrue(end['complete'])
        self.assertEqual(rows[0]['provenance'], source)
        self.assertEqual(rows[1]['match_hex'], '414241')
        self.assertEqual(rows[1]['category'], 'algorithm')
        self.assertEqual(rows[3]['source_length'], '2')
        self.assertIn(':data:pair:bytes=4142:provenance=' + source, self.invoke(*rules))
        output = self.invoke('--context', '2', *rules)
        for part in ('!![AB]AB', 'AB[AB]', 'Signature  triple (algorithm pattern)',
                     'Provenance  ' + source, 'Stored bytes  41 42 41', '6 finding(s), complete'):
            self.assertIn(part, output)
        self.assertEqual(self.file.read_bytes(), data)
        self.file.write_bytes(bytes(b ^ 0xee for b in data))
        *transformed, end = self.records('--transform', 'xor:238', *rules)
        self.assertEqual([r['signature'] for r in transformed], [r['signature'] for r in rows])
        self.assertEqual(transformed[0]['view'], 'xor')
        self.assertEqual(transformed[0]['match_hex'], '4142')
        self.assertTrue(self.records(*rules, code=1)[0]['complete'])

        database.write_bytes(b'even|data|*|2|4142|sample\n')
        self.file.write_bytes(b'!AB!ABAB')
        hit, end = self.records(*rules, '--limit', '1')
        self.assertEqual(int(hit['source_offset'], 16), 4)
        self.assertTrue(end['limited'])
        self.assertFalse(end['complete'])
        self.file.write_bytes(b'')
        self.assertTrue(self.records(*rules, code=1)[0]['complete'])
        folder = self.file.parent / 'tree'
        folder.mkdir()
        for name in ('b', 'a'):
            (folder / name).write_bytes(b'AB')
        a, b, end = self.records('-r', *rules, folder)
        self.assertEqual([Path(r['path_display']).name for r in (a, b)], ['a', 'b'])
        self.assertTrue(end['complete'])
        self.assertFalse(self.records(*rules, folder / 'missing', code=2)[-1]['complete'])

        valid = b'example|data|*|1|00|fixture'
        for bad in [b'', b'# comments', b'TITLE\n Test', b'bad|data', valid+b'|extra',
                    valid+b'\n'+valid, valid+b'\x1b', valid+b'\x00', valid+b'\rX',
                    b'a b|data|*|1|ab|x', b'a|other|*|1|ab|x', b'a|data|0|0|ab|x',
                    b'a|data|*|3|ab|x', b'a|data|1|4|ab|x', b'a|data|*|1|aa|   ',
                    b'a|data|*|1|zz|x', b'a|data|*|1|123|x', b'a|data|*|1||x',
                    b'a|data|18446744073709551616|1|aa|x', b'a|data|*|1|'+b'ab'*129+b'|x',
                    b'#'*1025, b'#\n'*65537, b'\n'.join(str(i).encode()+valid for i in range(129))]:
            database.write_bytes(bad)
            self.assertEqual(self.invoke(*rules, code=2), '')
        database.write_bytes(valid)
        for extra in [('--auto',), ('--max-gap', '0'), ('--hex',), ('--convert',),
                      ('--decode', 'base64'), ('--morph', 'raw'), rules]:
            self.invoke(*rules, *extra, code=2)

    def database(self):
        import gzip
        import io
        import lzma
        import zipfile
        rules = ('--signatures', Path(__file__).resolve().parents[1] / 'data' / 'signatures.gm')
        archive = io.BytesIO()
        with zipfile.ZipFile(archive, 'w') as z:
            z.writestr('entry', b'fixture')
        samples = {'PNG': b'\x89PNG\r\n\x1a\n', 'MZ': b'MZ', 'ELF': b'\x7fELF',
                   'gzip-deflate': gzip.compress(b'fixture'), 'XZ': lzma.compress(b'fixture'),
                   'ZIP-local': archive.getvalue()}
        for name, data in samples.items():
            self.file.write_bytes(data)
            hit, end = self.records(*rules)
            self.assertEqual((hit['signature'], hit['category']), (name, 'format'))
            self.assertTrue(data.startswith(bytes.fromhex(hit['match_hex'])))
            if name != 'ZIP-local':
                self.file.write_bytes(b'!' + data)
                self.invoke(*rules, code=1)
        # Independent bit recurrence and exact integer cube roots.
        def crc_word(n):
            for _ in range(8):
                n = (n >> 1) ^ (0xedb88320 if n & 1 else 0)
            return n

        def cube_fraction(n):
            lo, hi = 0, 1 << 34
            while lo + 1 < hi:
                mid = (lo + hi) // 2
                if mid**3 <= n << 96:
                    lo = mid
                else:
                    hi = mid
            return lo % (1 << 32)

        for name, words in [('CRC32', [crc_word(n) for n in range(4)]),
                            ('SHA224-256', [cube_fraction(n) for n in (2, 3, 5, 7)])]:
            for suffix, order in [('le', 'little'), ('be', 'big')]:
                pattern = b''.join(n.to_bytes(4, order) for n in words)
                self.file.write_bytes(b'.' * 65535 + pattern)
                hit, end = self.records(*rules)
                self.assertEqual((hit['signature'], hit['category']), (name+'-'+suffix, 'algorithm'))
                self.assertEqual((int(hit['source_offset'], 16), hit['match_hex']), (65535, pattern.hex()))
                self.file.write_bytes(pattern[:-1] + bytes([pattern[-1] ^ 1]))
                self.invoke(*rules, code=1)

    def transforms(self):
        for op, value, inverse in [('xor', 170, lambda b: b ^ 170),
                                   ('add', 255, lambda b: (b + 1) % 256),
                                   ('sub', 251, lambda b: (b - 5) % 256)]:
            start = 65533
            sample = b'Lamp\x00\xff'
            plain = b'.' * start + sample + b'!!' + sample
            data = bytes(map(inverse, plain))
            self.file.write_bytes(data)
            selected = ('--transform', f'{op}:{value:#x}')
            first, last, end = self.records(*selected, '--hex', sample.hex())
            self.assertEqual([int(r['source_offset'], 16) for r in (first, last)], [start, start+8])
            self.assertEqual((first['view'], first['value'], first['match_hex']),
                             (op, value, sample.hex()))
            self.assertEqual(first['source_length'], '6')
            self.assertTrue(end['complete'])
            self.assertIn(':span=6:bytes=' + sample.hex(), self.invoke(*selected, '--hex', sample.hex()))
            self.invoke('--hex', sample.hex(), code=1)
            self.invoke('--transform', op + ':0', 'Lamp', code=1)
            output = self.invoke(*selected, '--context', '2', 'Lamp')
            self.assertIn('..[Lamp]..', output)
            self.assertIn('Stored bytes  ' + data[start:start+4].hex(' '), output)
            self.assertIn('Transformed bytes  4c 61 6d 70', output)
            region = ('--offset', str(start), '--length', '6')
            output = self.invoke('--inspect', *selected, *region)
            self.assertIn('View  ' + selected[1], output)
            self.assertIn(sample.hex(' '), output)
            output = self.invoke('--inspect', '--candidates', op, '--first', str(value-1),
                                 '--limit', '2', *region)
            self.assertIn('unranked', output)
            self.assertIn(selected[1] + '  ' + sample.hex(' '), output)
            self.assertEqual(output.count(op + ':0x'), 2)
            self.assertEqual(self.file.read_bytes(), data)

        self.file.write_bytes(b'B' * 65538)
        top = self.invoke('--inspect', '--candidates', 'add', '--first', '0xff')
        self.assertEqual(top.count('add:0x'), 1)
        rows = self.records('--transform', 'sub:1', '--limit', '2', 'AA')
        self.assertEqual([int(r['source_offset'], 16) for r in rows[:-1]], [0, 1])
        self.assertFalse(rows[-1]['complete'])
        for bad in ('xor', 'xor:', 'add:-1', 'sub:256', 'xor:1:2', 'rotate:1', 'add:0x'):
            self.invoke('--transform', bad, 'a', code=2)
        for args in [('--decode', 'base64'), ('--auto',), ('--transform', 'xor:1')]:
            self.invoke('--transform', 'add:1', *args, 'a', code=2)
        for args in [('--first', '256'), ('--length', '257'), ('--limit', '33'),
                     ('--transform', 'sub:1'), ('--candidates', 'xor')]:
            self.invoke('--inspect', '--candidates', 'xor', *args, code=2)
        self.file.write_bytes(b'')
        self.assertIn('no candidates', self.invoke('--inspect', '--candidates', 'sub'))
        self.invoke('--transform', 'xor:0', 'A', code=1)

    def conversion(self):
        def convert(*args, code=0):
            p = subprocess.run([PROGRAM, '--convert', *args], capture_output=True, timeout=5)
            self.assertEqual(p.returncode, code, (args, p.stderr))
            if code:
                self.assertFalse(p.stdout)
            return p.stdout

        data = bytes(range(256))
        row = json.loads(convert('--json', '--hex', data.hex()))
        self.assertEqual(row['schema'], 'grepmorph.convert.v1')
        self.assertEqual(row['decimal'], list(data))
        self.assertEqual(row['binary'], ''.join(f'{b:08b}' for b in data))
        for mode, value in [('--decimal', ' '.join(map(str, row['decimal']))),
                            ('--binary', row['binary']), ('--hex', row['hex'])]:
            self.assertEqual(convert('--raw-output', mode, value), data)
        self.assertEqual(convert('--binary', '--raw-output', '01001000 01101001'), b'Hi')
        self.assertEqual(convert('--raw-output', '--escaped', r'A\0\n\xff'), b'A\0\n\xff')
        self.assertIn(b'ASCII    Hi', convert('--hex', '4869'))
        self.assertEqual(convert('--raw-output', '--morph', 'utf16-be', 'Hi'), 'Hi'.encode('utf-16be'))
        self.assertEqual(convert('--raw-output', '--hex', '--morph', 'hex-colon', '00FF'), b'00:ff')
        for bits in (8, 16, 32, 64):
            for short, order in [('le', 'little'), ('be', 'big')]:
                for signed in (False, True):
                    morph = ('int' if signed else 'uint') + str(bits)
                    if bits > 8:
                        morph += '-' + short
                    bound = 1 << (bits - int(signed))
                    low = -bound if signed else 0
                    for value in (low, bound - 1, 42):
                        row = json.loads(convert('--json', '--morph', morph, '--', str(value)))
                        self.assertEqual(row['hex'], value.to_bytes(bits//8, order, signed=signed).hex())
                        key = 'byte' if bits == 8 else short
                        self.assertEqual(row[key]['signed' if signed else 'unsigned'], str(value))
                    for value in (low - 1, bound):
                        convert('--morph', morph, '--', str(value), code=2)
        for suffix, order in (('be', '>'), ('le', '<')):
            for bits, fmt in ((32, 'f'), (64, 'd')):
                morph = f'float{bits}-{suffix}'
                for value in (-0.0, 123.45):
                    row = json.loads(convert('--json', '--morph', morph, '--', str(value)))
                    expected = struct.pack(order + fmt, value)
                    self.assertEqual(bytes.fromhex(row['hex']), expected)
                    self.assertEqual(convert('--raw-output', '--morph', morph, '--',
                                             row[suffix]['float']), expected)
        rows = [json.loads(line) for line in convert('--json', '--number', '12000').splitlines()]
        self.assertEqual([r['hex'] for r in rows[:2]], ['e02e', '2ee0'])
        for args in [(), ('',), ('a', 'path'), ('--raw-output', '--text', 'A'),
                     ('--json', '--raw-output', 'A'), ('--limit', '1', 'A'),
                     ('--binary', '101'), ('--binary', '01010002'), ('--binary', ' '),
                     ('--decimal', '256'), ('--decimal', '0 -1'), ('--decimal', '1,2'),
                     ('--decimal', '--binary', '00000000'), ('--hex', '0'),
                     ('--morph', 'float32-le', '1e100'), ('--number', '18446744073709551616')]:
            convert(*args, code=2)

    def representations(self):
        def check(data, *args):
            self.file.write_bytes(b'|' * 65535 + data)
            row, end = self.records(*args)
            self.assertEqual(int(row['source_offset'], 16), 65535)
            self.assertEqual(int(row['source_length']), len(data))
            self.assertTrue(end['complete'])

        for bits in (8, 16, 32, 64):
            for suffix, order in (('-le', 'little'), ('-be', 'big')):
                name = 'int8' if bits == 8 else f'int{bits}{suffix}'
                lim = 1 << (bits - 1)
                for n in (-lim, -1, lim - 1):
                    check(n.to_bytes(bits // 8, order, signed=True), '--morph', name, '--', str(n))
                for n in (-lim - 1, lim):
                    self.invoke('--morph', name, '--', str(n), code=2)
        for prec, fmt in ((32, 'f'), (64, 'd')):
            for suffix, order in (('-le', '<'), ('-be', '>')):
                for n in ('-0', '1.25e-3'):
                    check(struct.pack(order + fmt, float(n)), '--morph', f'float{prec}{suffix}', '--', n)
        for bad in ('nan', 'inf', ' 1', '0x1p2', '1e', '1e500', '1e-500', '1.2x'):
            self.invoke('--morph', 'float32-le', bad, code=2)
        for enc in ('utf-32-le', 'utf-32-be', 'cp1252'):
            name = 'windows-1252' if enc == 'cp1252' else enc.replace('utf-', 'utf')
            value = 'ascii' if os.name == 'nt' else 'é€' if enc == 'cp1252' else 'é🦊'
            check(value.encode(enc), '--morph', name, value)
        if os.name != 'nt':
            self.invoke('--morph', 'windows-1252', '🦊', code=2)
        check(b'A\0\xff\n\\', '--escaped', r'A\0\xff\n\\')
        for bad in ('\\', r'\x', r'\x1', r'\xNN', r'\q'):
            self.invoke('--escaped', bad, code=2)
        for name, stored in [('space', 'Fa 0b'), ('colon', 'FA:0B'), ('dash', 'fa-0B'),
                             ('escaped', r'\xFa\x0b')]:
            check(stored.encode(), '--hex', '--morph', 'hex-' + name, 'fa0b')
        token = base64.urlsafe_b64encode(b'\xfb\xff!ab')
        for data in (token, token.rstrip(b'=')):
            check(data, '--decode', 'base64url', '!ab')
            self.invoke('--decode', 'base64', '!ab', code=1)
        for token in (b'-/8=', b'Zh', b'Zg=', b'a', b'Zg==='):
            self.file.write_bytes(token)
            self.invoke('--decode', 'base64url', 'f', code=1)

    def presets(self):
        self.file.write_bytes(b'abc|a\0b\0c\0|61-62-63|eGFiYw==|_2FiYw')
        rows = self.records('--auto', 'abc')
        self.assertEqual({r['view'] for r in rows[:-1]}, {'file', 'base64', 'base64url'})
        self.assertIn('hex-dash', [r['morph'] for r in rows[:-1]])
        self.assertIn('utf16-le', [r['morph'] for r in rows[:-1]])
        self.file.write_bytes(struct.pack('<Hhf', 12000, -200, 1.5))
        for query, name in [('12000', 'uint16-le'), ('-200', 'int16-le'), ('1.5', 'float32-le')]:
            self.assertEqual(self.records('--number', '--', query)[0]['morph'], name)
        for value in ('18446744073709551616', '-9223372036854775809', 'junk', '1e'):
            self.invoke('--number', '--', value, code=2)
        self.file.write_bytes(b'|' * 65535 + b'abbxc|aaa')
        row, end = self.records('--max-gap', '1', 'abc')
        self.assertEqual((int(row['source_offset'], 16), row['source_length']), (65535, '5'))
        self.assertEqual(self.records('--max-gap', '0', 'aa'), self.records('aa'))
        self.assertEqual(len(self.records('--max-gap', '1', 'aa')), 3)
        limited = self.records('--limit', '1', 'aa')
        self.assertEqual(len(limited), 2)
        self.assertTrue(limited[-1]['limited'])
        self.assertFalse(limited[-1]['complete'])
        for args in [('--limit', '0'), ('--max-gap', '257'), ('--max-gap', '1', '--text'),
                     ('--auto', '--number'), ('--limit', '-1'), ('--number', '--morph', 'raw')]:
            self.invoke(*args, 'a', code=2)

    def context(self):
        self.file.write_bytes(b'Fa0B|' + b'!' * 65528 + b'abcabc')
        text = self.invoke('--context', '4', '--morph', 'hex-text', '--hex', 'fa0b')
        self.assertIn('[Fa0B]|!!!', text)
        self.assertIn('46 61 30 42', text)
        text = self.invoke('--context', '3', 'abc')
        self.assertIn('!!![abc]abc', text)
        self.assertIn('abc[abc]', text)
        self.assertIn('2 finding(s), complete', text)
        self.assertIn('limited', self.invoke('--readable', '--limit', '1', 'abc'))
        self.file.write_bytes(b'|' + base64.b64encode(b'xxabcZabc!') + b'|')
        text = self.invoke('--context', '2', '--decode', 'base64', 'abc')
        self.assertIn('Encoded  |[eHhhYmNa]', text)
        self.assertIn('xx[abc]Za', text)
        self.assertIn('cZ[abc]!', text)
        self.assertIn('2 finding(s)', text)
        self.invoke('--context', '257', 'abc', code=2)
        self.invoke('--json', '--readable', 'abc', code=2)
        self.file.write_bytes(b'abc\x1b\x01')
        self.assertNotIn('\x1b', self.invoke('--readable', 'abc'))

        for codec in ('utf-16-le', 'utf-16-be', 'utf-32-le', 'utf-32-be'):
            self.file.write_bytes(b'!' + 'near abc here'.encode(codec))
            text = self.invoke('--context', '23', '--morph', codec.replace('utf-', 'utf'), 'abc')
            self.assertIn('Wide text  near [abc] here', text)

    def inspection(self):
        self.file.write_bytes(b'\xe0\x2e\0hello!\0' + 'world'.encode('utf-16le') +
                              b'\0\0' + 'colour'.encode('utf-16be') + b'\0\0|Y2x1ZQ==|Y2x1ZQ=A|')
        output = self.invoke('--inspect')
        for part in ('Whole file', 'unknown signature', 'hello!', 'UTF-16LE candidate',
                     'UTF-16BE candidate', 'world', 'colour', 'clue'):
            self.assertIn(part, output)
        self.assertEqual(output.count('Base64 candidate'), 1)
        self.assertNotIn('unsigned', output)
        small = self.invoke('--inspect', '--offset', '0x0', '--length', '2')
        self.assertIn('16-bit LE  unsigned 12000', small)
        self.assertIn('Selected region', small)
        self.assertNotIn('hello', small)
        for args in [('--offset', '-1'), ('--offset', '999'), ('--length', '65537'),
                     ('--length', '0'), ('--limit', '33'), ('--offset', '18446744073709551616')]:
            self.invoke('--inspect', *args, code=2)
        self.file.write_bytes(b'')
        self.assertIn('Whole file  0', self.invoke('--inspect'))
        self.file.write_bytes(b'\x89PNG\r\n\x1a\n' + b'a' * 5000)
        self.assertIn('PNG signature', self.invoke('--inspect'))
        self.assertNotIn('Base64 candidate', self.invoke('--inspect'))

    def hardening(self):
        # Enumerate independent paths for every binary string of eight bytes.
        import itertools
        data = b'||||'.join(bytes(t) for t in itertools.product(b'ab', repeat=8))
        self.file.write_bytes(data)
        for q in (b'aaa', b'abba', b'baba'):
            paths = {}
            for start, c in enumerate(data):
                if c != q[0]:
                    continue
                positions = {start}
                for c in q[1:]:
                    positions = {j for i in positions for j in range(i+1, min(i+4, len(data)))
                                 if data[j] == c}
                if positions:
                    paths[start] = min(positions) - start + 1
            hits = self.records('--max-gap', '2', q.decode())[:-1]
            self.assertEqual([(int(r['source_offset'], 16), int(r['source_length']))
                              for r in hits], list(paths.items()))
        self.file.write_bytes(base64.urlsafe_b64encode(b'\xfb\xff' + b'z'*65533 + b'abc').rstrip(b'='))
        output = self.invoke('--decode', 'base64url', '--context', '2', 'abc')
        self.assertIn('zz[abc]', output)
        self.assertIn('decoded offset 0xffff', output)
        if os.name == 'posix':
            with self.file.open('wb') as f:
                f.seek(2**32 + 7)
                f.write(b'edge')
            self.assertIn('edge', self.invoke('--inspect', '--offset', '0x100000007'))
        if sys.platform.startswith('linux'):
            self.file.write_bytes(b'x'*65536)
            with open('/dev/full', 'wb') as full:
                run = subprocess.run([PROGRAM, '--json', 'x', self.file], stdout=full,
                                     stderr=subprocess.PIPE, timeout=5)
            self.assertEqual(run.returncode, 2)
            self.assertIn(b'output write failed', run.stderr)


if __name__ == '__main__':
    unittest.main(defaultTest='Acceptance.' + CASE)
