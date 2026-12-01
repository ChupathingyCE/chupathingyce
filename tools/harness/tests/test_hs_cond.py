"""cond, as Halo's compiler makes it (in Halo CE's too): a chain of ifs, each clause's test in order, the first true
one's body run as a begin, a clause's type checked as an if's, and none of the cond's type when no test is true.
No cond call is left for the runtime, which has no evaluator for one (#2149)."""
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from harness import CHECK_FAILED, build, enum_with, function, mutated, read, run

CASES = ['nested', 'one-clause', 'clause-without-result', 'clause-not-a-pair']


def generated(fault=None):
    hs_h = read('source/hs/hs.h')
    compile_c = read('source/hs/hs_compile.c')
    config = '\n'.join([
        enum_with(hs_h, '_hs_type_boolean,'),
        enum_with(hs_h, '_hs_function_cond,'),
        enum_with(read('source/hs/hs_compile.c'), '_hs_syntax_node_primitive_bit'),
    ]) + '\n'
    code = '\n'.join([
        function(compile_c, 'hs_parse_cond_recursive'),
        function(compile_c, 'hs_parse_cond'),
    ])
    if fault:
        code = mutated(code, *fault)
    return (('config.inc', config), ('under_test.inc', code))


@pytest.mark.parametrize('case', CASES)
def test_case(case):
    status, output = run(build('hs_cond', generated()), case)
    assert status == 0, output


def test_negative_control_no_match():
    # (no true test gives 7, not none of the cond's type)
    fault = ('new_expression->data = 0;', 'new_expression->data = 7;')
    status, output = run(build('hs_cond', generated(fault)), 'nested')
    assert status == CHECK_FAILED, output


def test_negative_control_clause_without_result():
    # (a clause with a test and no result taken, as the January build's test let it)
    fault = ('if (condition_expression->next_node_index != NONE)', 'if (TRUE)')
    status, output = run(build('hs_cond', generated(fault)), 'clause-without-result')
    assert status == CHECK_FAILED, output
