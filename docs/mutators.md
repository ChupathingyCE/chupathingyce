# Mutators

A mutator changes the rules of a game: it sets values in the tags of the map
being played (a weapon's rate of fire, a projectile's speed, a decal's
colour), scales the nodes of objects (Big head), and turns on a few effects
the game has built in (what a player does as they die, the mark an explosion
leaves). A mutator is only data, a `mutator.toml`. It can set nothing but the
fields listed under [Tag edits](#tag-edits), each checked against its type
and range, so a game with a mutator is no more than a map built with those
values would be.

The design is GulchCE's, and the four stock mutators are GulchCE's, byte for
byte. The code is `port/linux/src/port_mutators.c` (the folders and
`mutator.toml`), `port/linux/game/mutator_tags.c` (the tag edits),
`object_pose.c` (poses), `object_death.c` (deaths) and `explosion_decals.c`
(explosions).

A mutator is not a [mod](mods.md). A mod changes what a map looks and sounds
like on your machine. A mutator changes how the game plays, so every machine
in a game has to play the same ones.

## Playing them

Turn mutators on and off in either of these menus:

- **GAME SETUP**, the screen before the lobby when you host a game, in both
  the Xbox and the Chupathingy menus. The lobby's GAME SETUP row opens it too,
  in split screen as well. MUTATORS shows how many are on. Open it for a row per mutator (ON or OFF),
  then a row per option of the mutators that are on. X, which puts GAME
  SETUP back to its defaults, turns them all off. START GAME (DONE in split
  screen) saves what you chose. B leaves without saving.
- **DELTA › SETTINGS › MODS**, under MUTATORS: the same rows. Each change is
  saved as it is made. During a game it takes effect the next time a map
  loads. This page is the Mods menu ([mods.md](mods.md#the-mods-menu)).
  It can be opened at any time, even during a game.

A mutator that can't be played shows CAN'T PLAY, with a line saying why (see
[What isn't played yet](#what-isnt-played-yet)).

Both menus write two settings in `config.toml` (see [settings.md](settings.md)):

- `game.mutators`: the ids of the mutators that are on, separated by commas
  (`HALO_MUTATORS` in the environment). Empty plays none.
- `game.mutator_options`: each option the host has set, as the mutator's id,
  a dot, the option's id, an equals sign and the percentage, separated by
  commas (`paintball.speed=150,paintball.drop=50`). An option that isn't
  listed is played at its default.

The edits are made after a map's tags have loaded and been checked, before any
of its objects is made. They are undone before the next game's are made. The
main menu's map plays no mutators.

### Network games

The host's mutators are the game's. The host sends its clients the tag edits
of the mutators it plays over Delta Peer, and each client plays those in
place of its own ([peer.md](delta/peer.md#mutators)). A client doesn't need
the mutators' files, and its own `game.mutators` doesn't matter in another's
game. Every edit is checked by the client's own build before any is made, as
its own mutators are, so a host can send nothing a `mutator.toml` couldn't
say.

- A host playing mutators plays only with Chupathingy builds that take
  them. A machine without Delta (OpenCE, Custom Edition) or an older build
  is dropped with "This game plays mutators, which only a newer Chupathingy
  plays".
- A client leaves a game whose mutators didn't all arrive before it began,
  or that its build can't play (a newer host's), with a line saying why.
- A machine joining a game in progress starts once it has the host's set.
- A host that sends none (OpenCE's, an older Chupathingy) plays no mutators
  to its clients.

The dedicated server hosts, so it plays its own and sends them. Split screen
is one machine, so every player plays the same mutators.

## Where they are

The mutators are read from two folders of the data root (the folder with
`maps/`; on Android the app's data folder):

```
stock_mutators/
  accurized_ma5b/mutator.toml
  big_head/mutator.toml
  paintball/mutator.toml
  revolved_plasma_rifle/mutator.toml
mutators/
  my_mutator/
    mutator.toml
```

`stock_mutators` holds the mutators the game comes with. They are built into
the game (`port/assets/mutators`). The game writes them into
`stock_mutators` each time it looks for mutators, over what is there, so
that you can read and copy them. A change to one is lost, so copy it into
`mutators` under a new id first. If the folder can't be written, the game
plays its own copies.

`mutators` is yours. Each folder in it with a `mutator.toml` is a mutator.
They are read in the alphabetical order of their folders' names, after the
stock mutators. Where two mutators that are on set the same value, the one
read later sets it.

The stock mutators:

| Mutator | What it does |
| --- | --- |
| Accurized MA5B (`accurized_ma5b`) | The assault rifle zooms 2x with the pistol's scope. Its bullets spread from 0.05 to 3 degrees, carry 300 world units and ricochet off stone, metal, ice and energy shields. |
| Big head (`big_head`) | Every biped's head, players' and AI's, is drawn and hit at two and a half times its size. |
| Paintball (`paintball`) | GoldenEye's paintball mode. Every weapon fires slow, dropping paint rounds. Hits leave bright splotches, explosions leave one as big as their blast, and players are teleported out as they die. PAINT SPEED (25–200%) and PAINT DROP (0–300%) are its options. |
| Revolved plasma rifle (`revolved_plasma_rifle`) | The plasma rifle as Combat Evolved has it, without its zoom: 6 to 9 shots a second, a spread of at most 0.75 degrees, slower bolts of 13 damage that reach 45 world units, and less overheating and wear. |

### Ids

A mutator is named in `game.mutators` by its `id`, or by its folder's name if
it has no id. An id is lowercase letters, digits and underscores. If a mutator
read earlier already has the id:

- the same mutator again (its files have the same SHA-256) is played once;
- another is given its id and its folder's name (`big_head@my_big_head`);
- if that is taken too, its id and the start of its files' SHA-256
  (`big_head@3fa2c1`).

Its files aren't changed. It keeps that id for as long as its folder and files
do.

## mutator.toml

Every key is optional, but a mutator has to change something this build plays.

```toml
name = "Big head"          # what the menus show (else the folder's name)
id = "big_head"            # what game.mutators names it by (else the folder's name)
version = "2"
authors = ["Someone", "Someone else"]   # or one string
description = "..."        # GAME SETUP's line under its row
format = 6                 # the mutators' format it is made for
```

Then any of these, described below: `[[option]]`, `[[tags]]`, `[[pose]]`,
`[death]` and `[explosion]`.

`format` is the version of this format the mutator needs. This build plays
format 7. A mutator made for a later format is refused, with a line naming
both formats, so that it is never half played.

| Format | Adds |
| --- | --- |
| 2 | Tag edits |
| 3, 4 | Add-ons and their placements, an add-on's weapon (not played yet) |
| 5 | A script (not played yet) |
| 6 | Poses |
| 7 | Options, decals, every tag of a group (`tag = '*'` and `where`), `all` elements, `[death]` and `[explosion]` |

## Options

An option is a percentage the host sets, which scales numbers in the
mutator's tag edits. A mutator has at most 4.

```toml
[[option]]
id = "speed"               # lowercase letters, digits and underscores
name = "PAINT SPEED"       # what the menus show (else its id)
minimum = 25               # (else 0)
maximum = 200              # (else 400; at most 10000)
step = 25                  # what left and right step it by (else 25)
default = 100              # (else 100)
```

A number of a tag edit names the option it is scaled by:

```toml
initial_velocity = { value = 45, option = "speed" }
```

`value` is the number at 100%. At 150% the edit sets 67.5. The number is
checked at the option's minimum and maximum: a mutator whose edit would be
out of the field's range at either one is refused. A mutator scales at most
128 numbers by options.

## Tag edits

A `[[tags]]` table names a tag by its group and name, then the fields it sets:

```toml
[[tags]]
group = "weapon"
tag = 'weapons\pistol\pistol'
zoom_level_count = 1
zoom_in_sound = 'sound\sfx\weapons\sniper rifle\sniper_2x_zoom'
[tags.triggers.0]                  # an element of a block, by its index or name
rounds_between_tracers = 5
```

Write tag names in single quotes, so that the backslashes are kept as they are.

A value is a number, a name or a list of names:

- **A number** is checked against the field's range. Angles are in degrees,
  and speeds in world units a second (a world unit is 10 feet).
- **A tag** is named by its name, or `""` for none. It has to be of the field's
  group.
- **An enum** is one of its names (`potential_response = "reflect"`).
- **Flags** are a list of names (`flags = ["color_interpolate_in_hsv"]`), each
  one a bit turned on. The rest are turned off.

A block's element is named by its index (`triggers.0`) or, where its elements
have names, its name (`material_responses.stone`). `all` names every element of
the block (`[tags.material_responses.all]`). An array of numbers is named the
same way (`material_modifiers.dirt`, `color_lower_bound.red`).

A tag, element or tag named in a value that the map doesn't have is passed over
and logged, and the rest of the edits are made. Every machine plays the same
map, so every one passes over the same edits.

### Every tag of a group

`tag = '*'` edits every tag of the group the map has, including an add-on's. A
`where` narrows them down:

```toml
[[tags]]
group = "projectile"
tag = '*'
where = { fired = true }           # projectiles a weapon fires (not a grenade, nor one a vehicle throws out by itself)

[[tags]]
group = "decal"
tag = '*'
where = { type = ["scratch", "splatter", "burn"] }   # an enum field, and the values it may have
```

A `where` names one field, and only with `tag = '*'`.

### Copied elements

A block can be given the elements of the same block in another tag of the
group:

```toml
crosshairs = { from = 'weapons\pistol\pistol', elements = [1, 2], append = true }
screen_effects = { from = 'weapons\pistol\pistol' }
```

`elements` picks some of them by index (else all of them). `append = true` puts
them after the block's own elements, in place of replacing them. A copy of
more elements than the game holds is refused. One that would make a map's
block longer than that is passed over and logged.

### The fields

These are all the fields a mutator can set. Ranges are inclusive.

**`weapon`**

| Field | Kind |
| --- | --- |
| `zoom_level_count` | 0–32767 |
| `zoom_magnification_minimum`, `zoom_magnification_maximum` | 0–100 |
| `heat_recovery_threshold` | 0–1 |
| `heat_loss_per_second` | 0–10 |
| `age_heat_recovery_penalty`, `age_rate_of_fire_penalty` | 0–10 |
| `age_misfire_start`, `age_misfire_chance` | 0–1 |
| `active_camo_ding` | 0–1 |
| `active_camo_regrowth_rate` | 0–10 |
| `zoom_in_sound`, `zoom_out_sound` | a sound tag |
| `triggers` | a block, by index: the fields below |

`triggers`' elements:

| Field | Kind |
| --- | --- |
| `initial_rate_of_fire`, `final_rate_of_fire` | 0–300 |
| `rate_of_fire_acceleration_time`, `rate_of_fire_deceleration_time` | 0–60 |
| `rounds_between_tracers` | 0–32767 |
| `error_acceleration_time`, `error_deceleration_time` | 0–60 |
| `projectile_error_angle_lower_bound`, `projectile_error_angle_upper_bound` | 0–180 degrees |
| `heat_generated_per_round`, `age_generated_per_round` | 0–10 |

**`projectile`**

| Field | Kind |
| --- | --- |
| `maximum_range` | 0–10000 |
| `initial_velocity`, `final_velocity` | 0–1000 world units a second |
| `air_damage_range_lower_bound`, `air_damage_range_upper_bound` | 0–10000 |
| `water_damage_range_lower_bound`, `water_damage_range_upper_bound` | 0–10000 |
| `air_gravity_scale` | 0–100 |
| `model` | a model tag (the projectile drawn as something else) |
| `material_responses` | a block, by material: the fields below |

`material_responses`' elements:

| Field | Kind |
| --- | --- |
| `default_response`, `potential_response` | `disappear`, `detonate`, `reflect`, `overpenetrate`, `attach` |
| `potential_skip_fraction` | 0–1 |
| `potential_angle_lower_bound`, `potential_angle_upper_bound` | 0–180 degrees |
| `default_effect`, `potential_effect` | an effect tag |

**`weapon_hud_interface`**

| Field | Kind |
| --- | --- |
| `valid_crosshair_types` | flags: `aim`, `zoom`, `charge`, `flash_ammo`, `flash_heat`, `flash_total_ammo`, `flash_total_battery`, `reload`, `fired_with_no_ammo`, `threw_with_no_grenade`, `flash_ammo_none_for_reload`, `flash_secondary_ammo`, `flash_secondary_total_ammo`, `secondary_reload`, `fired_secondary_with_no_ammo`, `flash_secondary_ammo_none_for_reload`, `primary_trigger_ready`, `secondary_trigger_ready`, `flash_fired_battery_depleted` |
| `crosshairs` | copied elements only (at most 19) |
| `screen_effects` | copied elements only (at most 1) |

**`damage_effect`**

| Field | Kind |
| --- | --- |
| `damage_minimum`, `damage_lower_bound`, `damage_upper_bound` | 0–10000 |
| `active_camouflage_damage` | 0–1 |
| `material_modifiers` | an array, by material: 0–100 each |

**`decal`**

| Field | Kind |
| --- | --- |
| `flags` | flags: `geometry_inherited_by_next_decal_in_chain`, `color_interpolate_in_hsv`, `color_interpolate_along_farthest_hue_path`, `no_random_rotation`, `water_effect`, `SAPIEN_ONLY_snap_to_axis`, `SAPIEN_ONLY_incremental_counter`, `animation_loop`, `preserve_aspect` |
| `type` | `scratch`, `splatter`, `burn`, `painted_sign` |
| `map` | a bitmap tag (its shader's) |
| `framebuffer_blend_function` | `alpha_blend`, `multiply`, `double_multiply`, `add`, `subtract`, `component_min`, `component_max`, `alpha_multiply_add` |
| `color_lower_bound`, `color_upper_bound` | `red`, `green`, `blue`: 0–1 each |

The materials, by name or index in this order: `dirt`, `sand`, `stone`, `snow`,
`wood`, `hollow_metal`, `thin_metal`, `thick_metal`, `rubber`, `glass`,
`force_field`, `grunt`, `hunter_armor`, `hunter_skin`, `elite`, `jackal`,
`jackal_energy_shield`, `engineer`, `engineer_force_field`,
`flood_combat_form`, `flood_carrier_form`, `cyborg`, `cyborg_energy_shield`,
`armored_human`, `human`, `sentinel`, `monitor`, `plastic`, `water`, `leaves`,
`elite_energy_shield`, `ice`, `hunter_shield`.

## Poses

A `[[pose]]` scales and moves a node of the objects of a group as they are
drawn and hit:

```toml
[[pose]]
objects = "biped"          # biped, vehicle, weapon, equipment, scenery or object
tag = '...'                # one tag of the group (else all of them)
node = "head"              # a node of their models; "head" is a biped's head, whatever its model names it
scale = 2.5                # (else 1)
offset = [0, 0, -0.1]      # in its parent node's frame, in world units (else none)
```

## Deaths

`[death]` says what a unit of a group does as it dies:

```toml
[death]
objects = "biped"
effect = 'effects\coop teleport'   # played where it dies (else none)
body = "vanish"                    # "vanish" or "stays"
```

A body that vanishes is only hidden. It is still there for the dead player's
camera, the weapons it drops and the garbage collection that takes it away
later, and it doesn't go limp. Every machine plays the effect and hides the
body itself.

## Explosions

`[explosion]` names a decal every explosion leaves, whatever weapon made it:

```toml
[explosion]
decal = 'effects\decals\blood splats\blood grunt splat'
```

The decal is placed on what the explosion hit, or on the ground below one off a
wall or in the air. Its radius is the explosion damage's radius. An effect that
does no damage leaves none.

## What isn't played yet

A mutator that needs something this build doesn't do is refused whole, never
half played. The menus show it as CAN'T PLAY, with a line saying why:

- a format later than 7;
- an add-on (`addon`, `addon_weapon_menu` or `place`): "it adds an add-on,
  which this build does not play yet";
- a script (`script`): "it runs a script, which this build does not play yet";
- a field, group or name this build doesn't know, or a value out of its range;
- nothing this build plays at all.

### Limits

- 64 mutators are read; the rest are passed over and logged.
- A `mutator.toml` is at most 64 KiB.
- The tag edits of every mutator on come to at most 32 KiB.
- At most 4 options a mutator, and 128 numbers scaled by them.
