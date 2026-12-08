# Playlist native acceptance procedure

Manual, tiered acceptance for the personalization and playlist milestone. The
automated suites prove the data model, the codec, the replacement logic and the
code paths. They cannot show that a wallpaper visibly changed on a display, that a
thumbnail matches, or that a tray command did what its label says. This document
covers only what needs a human looking at a screen.

Nothing here runs during automated verification. Everything uses a disposable
profile and a disposable preset store, and none of it touches the installed
application or the user's own `%LOCALAPPDATA%\ShaderWall\multi.toml`.

## Preconditions

- A build of `ShaderWall.exe` and `ShaderWallSettings.exe` from
  `feature/personalization-playlist`, staged somewhere other than
  `%LOCALAPPDATA%\ShaderWall\app`. `build.cmd --build-only` puts them in
  `build\bin`; run them from there with an explicit `--config`.
- A scratch directory, for example `%TEMP%\sw-accept`. It holds `multi.toml` and
  `multi.toml.personalization.toml`. Delete it when finished.
- No running ShaderWall instance. The desktop ownership mutex refuses a second
  one, and the acceptance must not disturb the installed copy.
- At least two displays are needed for the independent-output tier. The other
  tiers need one.

Start every session with the disposable profile, never the default:

```
build\bin\ShaderWall.exe --multi --tray --config %TEMP%\sw-accept\multi.toml
```

The first run needs a profile. Create one with `--save-settings` so the file
appears, then edit it:

```
build\bin\ShaderWall.exe --multi --config %TEMP%\sw-accept\multi.toml --save-settings
```

## Tier 1 - a one-entry playlist is an ordinary fixed wallpaper

Purpose: a single wallpaper must not acquire playback controls, a cycle
deadline, or continuous rendering.

1. In the profile, set one monitor section to a one-entry playlist for
   `bundled:aurora`, sequential, no conditions.
2. Start the session. Confirm the wallpaper appears and `session.log` reports
   one attach for that display.
3. Leave it for two interval lengths (60 minutes at the default, or set
   `duration_seconds = 60` in the playlist to make this quick).
4. Confirm nothing switches, no `Switched wallpaper` line appears, and a
   static shader is not re-submitted every frame.

Fail if: playback options appear for one entry, a cycle deadline fires, or the
display renders continuously for a static shader.

## Tier 2 - day and night with ordinary time conditions

Purpose: two wallpapers and two time ranges, no schedule editor, no named
collection, no rule groups.

Use a short cycle so this is testable within minutes:

```toml
[[monitors.playlist.items]]
id = "day"
wallpaper = "bundled:horizon"
from = "07:00"
until = "19:00"

[[monitors.playlist.items]]
id = "night"
wallpaper = "bundled:aurora"
from = "19:00"
until = "07:00"
```

1. Set the system clock, or the profile's ranges, so that "now" is inside the
   day range. Start. Confirm Horizon appears and the diagnostics name `day` as
   the active occurrence.
2. Move the range boundaries so "now" falls into the night range, without
   restarting. Confirm the display switches at the boundary rather than
   waiting for the next cycle phase.
3. Confirm the switch happens at the local wall-clock boundary. If the test
   runs across a daylight-saving change, confirm it still fires at the local
   time, not at an unchanged UTC offset.
4. Confirm an overnight range starting on a weekday correctly covers the
   following early morning.

Fail if: both ranges apply at once with only one eligible, a boundary is missed,
or eligibility is evaluated from UTC.

## Tier 3 - overlapping ranges and rotation

Purpose: overlap is legal, and rotation actually advances.

```toml
order = "sequential"
duration_seconds = 60
```

Put `day` and `night` ranges so that both are eligible now, plus a third entry
with no conditions.

1. Confirm the diagnostics show more than one eligible entry.
2. Watch for at least three interval boundaries. Confirm it advances through the
   eligible entries and returns, and that history feeds Previous.
3. Set `order = "shuffle"`. Confirm selection is not in list order, every
   eligible entry appears across a few rounds, and it does not repeat the same
   entry twice in a row.

Fail if: only one entry ever plays, an ineligible entry plays, or shuffle is
deterministic in list order.

## Tier 4 - static wallpaper rotation

Purpose: switch on a deadline without forcing continuous rendering.

1. Put two static wallpapers in the playlist with a 60-second interval.
2. Confirm the display is idle between switches: the diagnostics report a
   retained static frame, not "rendering".
3. At the boundary, confirm the new wallpaper draws, then the display returns to
   idle.

Fail if: the desktop renders continuously between switches, or the switch does
not draw at all.

## Tier 5 - same shader, different presets

Purpose: defaults plus the new preset and local values, with no parameter
leakage and no unnecessary recompile.

Use two entries on the same wallpaper, one per authored preset, for example
`authored:Boreal` and `authored:Dusk` on `bundled:aurora`. Give the second entry
one local parameter override.

1. Confirm each entry shows its own preset appearance, and that the second also
   shows its local value.
2. Inspect `session.log` for the switch. Confirm no recompile is reported and no
   new swapchain is created; the change is a parameter update.
3. Return to the first entry. Confirm it does not inherit the second entry's
   local value.
4. Edit an authored preset declaration that specifies a value equal to the
   shader default. Confirm applying it still produces the declared appearance.

Fail if: a parameter from the previous entry survives, or a same-shader preset
change recompiles or recreates the surface.

## Tier 6 - live playlist edits while running

Purpose: a compatible edit preserves what it can, and the edited occurrence
stays selected.

Keep the editor open against the same disposable profile.

1. Reorder entries and Save. Confirm the active wallpaper does not change and
   the next switch follows the new order.
2. Change only the interval. Confirm the current wallpaper stays and its
   remaining time adjusts rather than restarting from the full interval.
3. Edit the active entry's preset or a local value. Confirm that same occurrence
   is republished with the new appearance. It must not jump to an unrelated
   entry.
4. Remove an inactive entry. Confirm the active one is untouched.
5. Add an entry. Confirm it participates in the next selection.
6. Change FPS, render scale, or HDR. Confirm the active occurrence and its
   appearance are preserved and the playlist does not reset.
7. Change a structural setting that the profile declares restart-required.
   Confirm the session says so and does not silently half-apply.

Fail if: an edit jumps away from the edited occurrence, a duration edit resets
elapsed time, or a rendering-policy change forces the fallback appearance.

## Tier 7 - tray commands

Purpose: Previous, Next and Pause rotation do what their labels say, separately
from rendering pause.

1. With a multi-entry playlist, open the tray menu. Confirm Previous, Next and
   Pause rotation are present and enabled.
2. With a one-entry playlist, confirm the same three are present but greyed.
3. Press Next. Confirm the next eligible wallpaper appears. Press Previous.
   Confirm it returns.
4. Enable Pause rotation. Confirm automatic cycling stops and the check mark sits
   on Pause rotation, not on Pause all wallpapers or a display pause.
5. While rotation is paused, press Next several times. Confirm manual stepping
   still works.
6. Quarantine a candidate: point an entry at a payload that will not compile.
   Press Next. Confirm the failure is reported, the previous good wallpaper stays
   on screen, and the next press moves on to another entry rather than retrying
   the broken one forever.
7. Confirm Pause all wallpapers still pauses rendering, independently, and that
   pausing rendering does not move the rotation selection on.

Fail if: the two pause commands are conflated, manual stepping is blocked by the
rotation pause, or a rejected candidate traps Next.

## Tier 8 - independent displays

Purpose: two outputs, independent playback, no shared state.

This tier needs two displays.

1. Give each display a different playlist. Confirm each shows its own wallpaper.
2. Confirm a shuffle on one does not reorder or advance the other.
3. Suspend or sleep the machine for longer than an interval. On resume, confirm
   there is no catch-up burst of switches; each display resumes its interval
   rather than firing several transitions at once.
4. Disconnect one display while running. Confirm the other keeps playing and the
   disconnected one is reported unavailable, retaining its last known good
   shader.
5. Reconnect it. Confirm it attaches again and resumes its own playlist.
6. Lock the session. Confirm nothing switches while locked, and that on unlock
   the current conditions are reevaluated once rather than replayed.

Fail if: one display's selection affects another, a resume triggers a burst, or a
lock leaks automatic transitions.

## Tier 9 - preset store behaviour

Purpose: explicit saves, no silent writes, stable IDs.

1. Save a user preset from the editor. Confirm `multi.toml.personalization.toml` appears in
   the scratch directory and the profile itself is unchanged until Apply.
2. Rename the preset. Confirm references still resolve; the stable ID, not the
   label, is the identity.
3. Delete a preset a playlist entry references. Confirm the deletion warns about
   references, and that the entry afterwards reports an unresolved reference
   rather than silently substituting a similar-looking preset or erasing the
   reference.
4. Open Settings without saving. Confirm no file is created or modified.
5. While the editor holds a preset draft, modify the store with a second process
   and save. Confirm the stale writer is rejected rather than overwriting the
   other change.

Fail if: opening Settings creates files, a deleted preset silently repoints, or a
stale write succeeds.

## Recording results

For each tier record: pass or fail, the profile used, the exact build commit
(`git rev-parse HEAD`), and for any failure the `session.log` excerpt and a
description of what was on screen. Visual correctness is a human judgement; a
green `verify --full` says nothing about it.

## What this procedure cannot cover

- The live editing lease and parameter streaming to a running engine. That is a
  separate follow-up milestone and is not present in this build.
- Localization rendering. The catalogues could not be compiled here because the
  gettext tooling is unavailable, so no translated native string or editor label
  has been rendered.
- Screensaver cycling, which this milestone deliberately does not add.
