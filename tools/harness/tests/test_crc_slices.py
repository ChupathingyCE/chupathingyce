"""The checksum eight bytes a step (HALO_CONSOLE_SAFE_SAVES, source/memory/crc.c): slicing-by-8 of the same CRC-32,
so the same results as the byte at a time, for any length, alignment and starting value, on 32 and 64 bits."""
import os
import re
import subprocess
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from harness import CHECK_FAILED, HARNESS, build, function, mutated, read, run, structure

CASES = ['known', 'random', 'pieces']


def generated(fault=None):
    source = read('source/memory/crc.c')
    globals_ = re.search(r'static unsigned long crc_slice_tables\[8\]\[256\];', source).group(0)
    code = '\n'.join([
        '#define HALO_CONSOLE_SAFE_SAVES 1',
        structure(source, 'crc_globals'),
        'static struct crc_globals crc_globals;',
        globals_,
        function(source, 'crc_new'),
        function(source, 'build_crc_table'),
        function(source, 'build_crc_slice_tables'),
        function(source, 'crc_checksum_buffer'),
    ])
    if fault:
        code = mutated(code, *fault)
    return (('under_test.inc', code),)


@pytest.mark.parametrize('case', CASES)
def test_case(case):
    status, output = run(build('crc_slices', generated()), case)
    assert status == 0, output


@pytest.mark.parametrize('case', CASES)
def test_case_64_bit(case, tmp_path):
    """the 64-bit builds' unsigned long is 64 bits"""
    (tmp_path / 'under_test.inc').write_text(generated()[0][1])
    executable = tmp_path / 'crc_slices64'
    command = [os.environ.get('CC', 'clang'), '-m64', '-std=gnu99', '-O2', '-Wall', '-Werror', '-Wno-unused-function',
               '-Wno-unused-variable', '-I', str(HARNESS / 'include'), '-I', str(tmp_path),
               str(HARNESS / 'tests' / 'crc_slices.c'), '-o', str(executable)]
    result = subprocess.run(command, capture_output=True, text=True)
    assert result.returncode == 0, result.stderr
    status, output = run(executable, case)
    assert status == 0, output


def test_negative_control():
    fault = ('crc_slice_tables[0][(high >> 24) & 0xFF]', 'crc_slice_tables[0][(high >> 16) & 0xFF]')
    status, output = run(build('crc_slices', generated(fault)), 'random')
    assert status == CHECK_FAILED, output


def test_the_desktop_keeps_the_byte_at_a_time():
    source = read('source/memory/crc.c')
    body = function(source, 'crc_checksum_buffer')
    assert body.count('#ifdef HALO_CONSOLE_SAFE_SAVES') == 2
