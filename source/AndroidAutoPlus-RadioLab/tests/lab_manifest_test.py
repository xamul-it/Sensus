#!/usr/bin/env python3
"""Exercise the exact manifest-field locator used by the IHU build."""
import ctypes
import pathlib
import subprocess
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    source = pathlib.Path(d) / 'test.c'
    library = pathlib.Path(d) / 'test.so'
    source.write_text('#include "labmanifest.h"\nint locate(const unsigned char *p, unsigned n) { return lab_category_offset(p,n); }\n')
    subprocess.run(['cc', '-shared', '-fPIC', '-I', str(root / 'src'), str(source), '-o', str(library)], check=True)
    locate = ctypes.CDLL(str(library)).locate
    locate.argtypes = [ctypes.c_char_p, ctypes.c_uint]
    locate.restype = ctypes.c_int
    def encoded(text): return b'\xff\xfe' + text.encode('utf-16le')
    def run(raw): return locate(raw, len(raw))
    for value in range(4):
        data = encoded('[Common]\nApplicationCategory     = %d\nAudioOutputPriority = 2\n' % value)
        off = run(data)
        assert off >= 0 and data[off:off+2] == bytes((48 + value, 0))
    for text in ('[Common]\nApplicationCategory=4\n', '[Common]\nApplicationCategory=20\n',
                 '[Common]\nApplicationCategory=2 3\n', '[Common]\nApplicationCategory=2\nApplicationCategory=3\n',
                 '[Common]\nApplicationCategory=2\nApplicationCategory=bad\n', '[Common]\nOtherApplicationCategory=2\n'):
        assert run(encoded(text)) == -1, text
    assert run(b'ApplicationCategory=0\n') == -1
    assert run(encoded('ApplicationCategory=0\n')[:-1]) == -1
    print('PASS manifest category locator: valid values, malformed and ambiguous manifests')
