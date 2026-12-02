# Map kinds

Each map the game loads is decided once, as it opens, to be of one or more
kinds (`port/linux/game/map_kind.c`). Everything that plays one kind its own
way reads that one value. Before, each part decided for itself from the
cache's version, OpenSauce's header, the MCC loader's state, the downloaded
list or the mode, each at its own time.

A map is often of several kinds at once. An SPV3 level is a Custom Edition
map, an OpenSauce map and an SPV3 one.

## The kinds

| Kind | What makes a map one |
| --- | --- |
| Xbox | An Xbox cache: the game's own maps, a map pack's, Stubbs'. |
| Custom Edition | A Halo PC Custom Edition cache (version 609). |
| HaloMD | A Halo PC retail cache (version 7), as HaloMD's maps are. |
| MCC | A map the MCC loader loads (`maps_mcc`). |
| OpenSauce | A Halo PC cache with OpenSauce's header at 0x70. Not on the consoles, which play these maps as Custom Edition maps. |
| Chimera Lua | A Halo PC cache with a Chimera Lua script of its own in its header (its address at 0x310, its size at 0x314). |
| Map pack | A map from a pack's folder (`maps_<pack>`). |
| Downloaded | A map downloaded from a server. |
| SPV3 | Any map played in SPV3 mode. |
| Stubbs | Any map played in Stubbs mode. |

The log names each map's kinds as it loads: `map kind: b30: xbox`,
`map kind: spv3a10@ce: custom edition, opensauce, spv3`.

## Who reads which

| Kind | Read by |
| --- | --- |
| Custom Edition, HaloMD | The Custom Edition loader and tag cache, tag reads, bitmap formats, Halo PC script behavior, Twiddlings' address table for Lua scripts (`cache_file_tags_are_ce`). |
| HaloMD | The loader's messages. |
| OpenSauce | The OpenSauce module: its tag layout, post-processing, script functions and globals, actor transforms, BSP sets, HUD and widget extensions (`opensauce_map_active`). |
| MCC | Every MCC path: scripts, HUD, campaign, network (`mcc_cache_tags_loaded`). |
| Chimera Lua | Nothing yet: it is there for the Lua layer to run a map's own script (#2107). |
| Downloaded | Map scripts: a downloaded map's may call and set less. |
| SPV3, Stubbs | Their modes (`spv3_mode_active`, `stubbs_mode_active`), which are on for the whole run. |

`cache_file_tags_are_ce`, `opensauce_map_active` and `mcc_cache_tags_loaded`
stay as the names the code calls, and each one now reads the map's kind.

## How long a kind lasts

A map's kinds stand from its open until the next map opens. The OpenSauce
and MCC kinds are the exception: each ends when its module lets go of the
map as it unloads, as those checks always did.
