"""A map's scripts may call any function and set any external global, as on the Xbox and in Halo PC, except the few
that reach past the map's own game; a downloaded map's are held to a few more (#2132)."""
import re
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from harness import CHECK_FAILED, build, enum_with, function, mutated, read, run

CASES = ['installed-map', 'downloaded-map']


def array(source, name):
    """A static list of names, as the source declares it."""
    match = re.search(r'^static char const \*const ' + re.escape(name) + r'\[\]=\s*\{.*?^\};', source, re.M | re.S)
    if not match:
        raise LookupError(f'list not found in the sources: {name}')
    return match.group(0)


def generated(fault=None):
    hs = read('source/hs/hs.c')
    externals = read('source/hs/hs_globals_external.c')
    config = '\n'.join([
        enum_with(read('source/hs/hs.h'), '_hs_function_set,'),
        enum_with(hs, '_hs_syntax_node_primitive_bit'),
        enum_with(hs, '_hs_node_refusal_downloaded_global'),
    ]) + '\n'
    code = '\n'.join([
        array(hs, 'hs_functions_denied_to_maps'),
        array(hs, 'hs_functions_denied_to_downloaded_maps'),
        array(hs, 'hs_globals_denied_to_downloaded_maps'),
        array(externals, 'hs_external_globals_denied_to_maps'),
        'static ' + function(externals, 'hs_external_global_settable_by_maps'),
        function(hs, 'hs_name_listed'),
        function(hs, 'hs_syntax_node_refusal'),
    ])
    if fault:
        code = mutated(code, *fault)
    return (('config.inc', config), ('under_test.inc', code))


@pytest.mark.parametrize('case', CASES)
def test_case(case):
    status, output = run(build('map_script_refusals', generated()), case)
    assert status == 0, output


def test_negative_control_functions():
    # (no list of what no map may call: profile_unlock_solo_levels runs)
    fault = ('if (hs_name_listed(function->name, hs_functions_denied_to_maps))', 'if (0)')
    status, output = run(build('map_script_refusals', generated(fault)), 'installed-map')
    assert status == CHECK_FAILED, output


def test_negative_control_globals():
    # (an allowlist that lets no map set a global, as before: set f3 is skipped)
    fault = ('\tif (global_index<0 || global_index>=(short)NUMBEROF(hs_external_globals))\n\t\treturn FALSE;',
             '\treturn FALSE;')
    status, output = run(build('map_script_refusals', generated(fault)), 'installed-map')
    assert status == CHECK_FAILED, output
