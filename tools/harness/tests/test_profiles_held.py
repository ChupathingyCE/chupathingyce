"""The profiles held in memory (HALO_CONSOLE_SAFE_SAVES, source/saved games/player_profile.c): a look at a profile
reads its file once, a profile written is what is seen next, and everything held is forgotten when the saved game
files' list changes (saved_game_files_generation), a profile's index being its place in it."""
import re
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from harness import CHECK_FAILED, build, function, mutated, read, run

CASES = ['once', 'written', 'list-changed', 'full', 'failed', 'default']


def generated(fault=None):
    source = read('source/saved games/player_profile.c')
    held = re.search(r'enum \{ PLAYER_PROFILES_HELD = 8 \};.*?\} player_profiles_held;', source, re.S).group(0)
    get = function(source, 'player_profile_get').replace('#ifdef HALO_CONSOLE_SAFE_SAVES', '#if 1')
    code = '\n'.join([
        held,
        function(source, 'player_profiles_held_check'),
        function(source, 'player_profile_held_get'),
        function(source, 'player_profile_held_set'),
        get,
    ])
    if fault:
        code = mutated(code, *fault)
    return (('under_test.inc', code),)


@pytest.mark.parametrize('case', CASES)
def test_case(case):
    status, output = run(build('profiles_held', generated()), case)
    assert status == 0, output


def test_negative_control():
    fault = ('if (player_profiles_held.generation != generation)', 'if (0)')
    status, output = run(build('profiles_held', generated(fault)), 'list-changed')
    assert status == CHECK_FAILED, output


def test_every_change_of_the_list_counts():
    source = read('source/saved games/saved_game_files.c')
    for name in ('enumerate_mapfile_start', 'set_nth_entry_in_mapfile', 'remove_nth_entry_in_mapfile',
                 'append_entry_to_mapfile'):
        assert 'saved_game_files_generation++;' in function(source, name), name


def test_a_failed_write_forgets_what_is_held():
    source = read('source/saved games/player_profile.c')
    assert function(source, 'player_profile_write_thread_proc').count('saved_game_files_generation++;') == 2
