"""init.txt split at '\\r', '\\n' or "\\r\\n", and an over-long line logged rather than split (#2120)."""
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from harness import CHECK_FAILED, build, function, mutated, read, run

CASES = ['lf', 'crlf', 'cr', 'mixed', 'unterminated', 'blank', 'tab', 'long', 'fits']
CONTROLS = [
    # fgets' rule: a lone '\r' does not end a line (a classic Mac file is one line)
    ("character != '\\n' && character != '\\r')", "character != '\\n')", 'cr'),
    # "\r\n" read as two line ends: a blank command after each line
    ("if (character != '\\n' && character != EOF)", "if (character != EOF)", 'crlf'),
    # the next line's first character lost
    ('ungetc(character, file);', ';', 'cr'),
    # an over-long line run as it was cut
    ('if (too_long)', 'if (FALSE)', 'long'),
]


def generated(fault=None):
    console = read('source/main/console.c')
    code = '\n'.join(function(console, name) for name in
                      ('console_read_init_line', 'console_execute_initial_commands', 'console_startup'))
    if fault:
        code = mutated(code, *fault)
    return (('under_test.inc', code),)


@pytest.mark.parametrize('case', CASES)
def test_case(case):
    status, output = run(build('init_txt_lines', generated()), case)
    assert status == 0, output


@pytest.mark.parametrize('before,after,case', CONTROLS)
def test_negative_control(before, after, case):
    status, output = run(build('init_txt_lines', generated((before, after))), case)
    assert status == CHECK_FAILED, output
