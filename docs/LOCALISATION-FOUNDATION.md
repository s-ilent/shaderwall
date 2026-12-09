# Localisation

Status: L1 pilot. The localisation foundation and the language selector are
implemented and verified. Japanese and French catalogues are in the tree and
listed in `LINGUAS`; every other language falls back to English. Neither
translation has had a native review, so the English text stays the reference.
English is the source language and the fallback.

## Runtime

ShaderWall uses the GNU gettext ecosystem rather than a private message format.
`xgettext`, `msgmerge` and `msgfmt` are the authoring tools, `.po` is the source
format and GNU `.mo` is the shipped format. ShaderWall never implements a
catalogue parser or a plural-rule evaluator.

| Field | Value |
|---|---|
| Runtime | `dp_intl` 1.0.0, zlib |
| Pin | `724e507cd5a120f7f8a3eb822266086cac746178` |
| Location | `third_party/dp_intl` (vendored, unmodified) |
| Linked into | `ShaderWallSettings.exe` only, statically |
| Adapter | `src/swlocale.h` |
| Model | `src/language_model.h` |

`libintl` was rejected. Its only language switch is `setlocale`, which changes
`LC_NUMERIC` and would alter floating-point formatting and parsing in a product
that serialises floating point parameters. It also uses 32-bit `unsigned long`
for plural counts on Windows, so a catalogue formula would disagree with the rest
of the product. `tinygettext` was rejected because it maps known plural formula
strings to functions instead of evaluating the formula, which truncates the
valid gettext space.

## Message identity

A message is migrating from its English text as the catalogue key to a stable
ID. `tri("log.copied", "Log copied.")` looks the ID up in the catalogue and
falls back to the English argument, so English still works with no catalogue.
The template keeps the English as a `#. English:` comment, the only place a
translator can read what an ID means. `extract` refuses an ID whose template
entry is missing, and refuses two different English texts for one ID. Call
sites that are not migrated yet still use `tr` with the English key, so both
forms coexist while the migration proceeds.

Two families keep the English key. A plural entry and a format-bearing entry
are validated by `msgfmt --check-format` against the `msgid`, so an ID as the
key would switch that check off. `trn`, `trcn`, `nformat` and `format` stay
English-keyed unless the checker learns to follow an ID.

Text chosen at runtime from a table also keeps the English key with `N_`.
`xgettext` extracts an ID only when it is a literal argument of the keyword
call, and an ID returned by a model function is invisible to it. The state
names in `diagnostic_model.h` are the current example: they are marked with
`N_` and translated at the display site.

For a message that is ID-keyed and carries `std::format` placeholders, `verify`
compares each translation with the English reference instead: the placeholder
count must match and an explicit argument number or name must be the same.
Reordering arguments stays legal, because a translation may need a different
word order.

## Candidate gate

The pinned upstream tree was cloned, inspected and tested before adoption.

| Gate | Result |
|---|---|
| Upstream test suite (`DP_INTL_BUILD_TESTS=ON`, static, MSVC Release) | 4/4, Everything is OK |
| `tools/locale_probe.py --std c++17` (Zig, `x86_64-windows-gnu`) | pass |
| `tools/locale_probe.py --std c++23` (Zig, `x86_64-windows-gnu`) | pass |
| Same sources, MSVC `/std:c++17` | pass |
| Same sources, MSVC `/std:c++latest` | pass |

The probe compiles and runs the label and adapter test sources against the pinned
tree with asserts live (`-UNDEBUG`), using `msgfmt --check --check-format` for the
fixtures. Both standards compile the same translation units, so the runtime is
valid whichever standard the product uses; ShaderWall itself moved to C++23 and
the integration was rebuilt and re-verified on that tree.

## Source review

The MO parser imposes real limits: 500 000 strings, 64 MB offsets and total
string data, 1 MB per string, a major-revision check, a null-terminator check per
string, and full UTF-8 validation including overlong forms, surrogates and
out-of-range code points. The plural evaluator checks overflow, underflow and
division by zero, and caps a compiled expression at 65 535 nodes.

One defect was found and is not fixed here: the plural expression compiler is
recursive with no depth limit. Measured with a crafted catalogue whose
`Plural-Forms` header holds nested parentheses:

| Nesting | Result |
|---|---|
| 20 000 | loads |
| 60 000 | process dies with `STACK_OVERFLOW` (0xC00000FD) |

The crash is not catchable, and the runtime's error text also embeds the whole
offending expression. The pinned source is **not** patched. The trade-off was
reviewed and accepted, because ShaderWall is the authoritative distributor of its
translations: contributions arrive by GitHub pull request, are reviewed and are
compiled into the official distribution, so a catalogue is a trusted asset rather
than untrusted input. The defence is the distribution process, not a local
runtime change.

That process is enforced rather than assumed. `validate_locale.cmd` loads every
catalogue in `locales` through this same runtime and fails the gate on any parse
or plural formula error, and it refuses a `.mo` with no `.po` source beside it so
a reviewer can reproduce and diff it. Packaging runs through the release gate, so
an unvalidated catalogue cannot ship. If a catalogue could ever arrive from
outside that process, the upstream fix must be adopted before the change ships.

## Build and packaging

`build.zig` compiles the nine runtime translation units into
`ShaderWallSettings.exe` statically. The renderer, the startup launcher and the
screensaver do not link it, so no localisation work can reach the rendering hot
path. There is no new DLL: the import table is identical to a build without the
runtime. The zlib notice ships as `ShaderWallSettings-dp_intl-LICENSE.txt`.

### Measured cost

Against a build of the same commit without the runtime, in the release
configuration. The product builds with `-std=c++23` since the language migration;
the figures below are from the migrated tree.

| Product | Before | After | Change |
|---|---|---|---|
| `ShaderWallSettings.exe` | 2 360 320 B | 2 493 952 B | +133 632 B (+5.7%) |
| `ShaderWall.exe` | 1 371 648 B | 1 371 648 B | byte-identical |
| `ShaderWallCompile.exe`, `ShaderWallStartup.exe`, `ShaderWall.scr` | | | byte-identical |

Catalogue footprint, measured as the private-byte delta of a process that loads
one catalogue and performs one lookup:

| Catalogue | Size | Private delta | Load | Lookup |
|---|---|---|---|---|
| Test fixture | 438 B | ~0 | 0.3 ms | 1.2 us |
| 2 000 messages | 305 KB | 332 KB | 3.9 ms | 2.5 us |
| 8 000 messages | 1.22 MB | 1.20 MB | 16.3 ms | 3.4 us |

Resident cost is roughly the MO size and loading is linear, at about 13 us per
message. That happens once at startup or on an explicit language change, never
per frame.

## Language selection

The preference is stored separately from every profile, in `language.toml` beside
`multi.toml`. It is not part of the desktop, screensaver or appearance document,
so changing it cannot discard an unsaved draft.

Values are `system`, an installed BCP 47 tag, or `en`. `system` resolves through
`GetUserPreferredUILanguages` with the runtime's language matching, which handles
Chinese script aliases (`zh-CN` to `zh-Hans`). English is the built-in source
language and needs no file, so the fallback works on a machine with no catalogues
at all.

The available set is the `locales` folder beside the executable: regular,
non-symlinked `.mo` files whose stem is a valid tag. A stored preference is only
ever matched against that manifest, so preference text never becomes a filesystem
path. A preference naming an installed but corrupt catalogue keeps the working
catalogue loaded, reports the failure in English and is not persisted over the
working value. A preference naming a tag that is not installed resolves to
English and stays persisted, so installing that catalogue later activates it.

Adapter results are owned `std::string` values, and every one that reaches a
`swui` slot is a named local of the function that draws the row, because a slot
callback runs after the call that created it. `verify --quick` enforces the same
rule for the `swutf8` helpers, whose `.c_str()` would otherwise hand out a
pointer into a temporary.

The catalogue is swapped between frames, never during one, so no page can be
rendered half in one language. No `setlocale` or `std::locale::global` call is
made anywhere; the runtime is independent of the C and C++ locales, and the
validators assert that `LC_NUMERIC` is unchanged.

## What the pilot covers

Localised: the application section heading, the start-at-sign-in control with its
help or blocked reason, the language selector, page titles and navigation group
headings, the footer sentences, and the Details, Revert and Apply commands with
their help text.

Not localised: everything else. Native window titles, tray menu items, dialog
controls, the screensaver, the library, the appearance and diagnostics pages, and
all log and error diagnostics remain English. The renderer and screensaver never
translate anything. Do not describe ShaderWall as localised on the strength of
this pilot.

Navigation and commands keep stable identities: page IDs stay untranslated,
group headings push a `groupId` rather than the displayed text, and command
labels carry an untranslated `###id` suffix, so the language never changes which
widget ImGui believes it is drawing. `src/ui/` remains catalogue-neutral: it knows
nothing about `swlang`, and `verify --quick` still proves it reaches no product
header.

Machine-readable data is deliberately not translated: page and command IDs, TOML
keys, file paths, shader identifiers, log detail and CLI syntax.

## Authoring workflow

```bat
python tools\locale_catalogs.py extract
python tools\locale_catalogs.py merge
python tools\locale_catalogs.py compile --out build\locales
```

Sources are `locales\<BCP47>.po`; `compile` writes `<BCP47>.mo`. `locales\LINGUAS`
lists the languages that ship, one tag per line; `compile` and `verify` process
only those, so a work-in-progress translation cannot reach a release by being
present. Without the file every `.po` is processed. `xgettext` runs
with the adapter keywords (`tr`, `trc`, `trn`, `trcn`, `label`, `labelc`) so
context and plural markers are extracted. Translators add `TRANSLATORS:` comments
explaining units and context. Do not build sentences by concatenating fragments,
and do not pass a translated string as a `printf` format argument;
`msgfmt --check --check-format` catches a mismatched format contract.

Catalogue sources are canonical. `extract` and `merge` rewrite the files they
touch: no `#: file:line` locations, one entry per message, entries in gettext
key order, and, for the template, ShaderWall's own header rather than
xgettext's placeholder text. `verify` fails when a source is not in that form,
and it also rejects the mechanical copy smells: a fragment that starts or ends
with whitespace, marketing verbs from the UI review guide, and emoji.

`merge` keeps the previous text on changed entries (`msgmerge --previous`) so a
translator can see what moved. An ambiguous string carries a `TRANSLATORS:`
comment at its call site, which `xgettext` copies into the template; the
comment explains the sense, not the implementation.

Text that is produced away from where it is shown, such as a model helper that
returns a reason, is marked with `N_` and translated at the display site. `N_`
returns the English unchanged, and `xgettext` extracts it through the same
keyword list, so the message still reaches a catalogue.

`verify` re-extracts when `xgettext` is installed and compares the message set
with the committed template. A source message that was never extracted, or a
removed one that still lingers, fails the gate instead of drifting silently.
Without `xgettext` that one check reports `SKIP`; the rest of the gate still
runs.

It also checks each `.po` header: `Language` must match the file name, the
charset must be UTF-8, and `Plural-Forms` and `Content-Transfer-Encoding` must be
present. A catalogue with an untrustworthy header is a broken language, not a
style issue.

`tools/locale_audit.py` inventories display text that bypasses the helpers,
because the extractor cannot see a literal handed straight to ImGui. A new
literal fails the gate against `tools/locale_literals.txt`; a line that is not
user-facing carries `// locale-audit: ignore` with a reason. The scan reads only
the first argument of known display calls on one line, so it is a floor for
regressions, not a proof of coverage.

A location changes whenever unrelated code above it moves, so it converts every
edit into template churn and buries the real change in a review diff. The
message text and its `TRANSLATORS:` comment are the context; a line number is
not. Order and uniqueness keep a regenerated template's diff limited to messages
that actually changed. The template names the project, the issue tracker and
the encoding; per-language fields such as `Language` and `Plural-Forms` belong
to each `.po` and are added by `msginit` or `msgmerge`, so the template does not
repeat their placeholders.

To try a language locally, put `<tag>.mo` in `locales\` beside
`ShaderWallSettings.exe` and pick it in General > Application.

## Verification

| Check | What it proves |
|---|---|
| `locale_label_test` | A translated label cannot change a widget ID or inject ImGui delimiters. |
| `locale_test` | The adapter loads, translates, pluralises and falls back, and leaves `LC_NUMERIC` alone. |
| `language_model_test` | Preference validation, manifest discovery, resolution, and the keep-on-failure rule. |
| `tools/locale_fixtures.py check` | A committed `.mo` fixture still matches its `.po` source. |
| `tools/locale_catalogs.py verify` | Catalogue sources compile and are canonical: no locations, sorted, unique, no copy smells, and the template carries ShaderWall's metadata. |
| `tools/locale_audit.py --check` | No new display literal bypasses the localisation helpers. |

These run from `validate_locale.cmd`, which the release gate invokes. The
fixtures are committed `.mo` files, so the gate does not need GNU gettext; the
fixture check reports `SKIP` rather than `PASS` when `msgfmt` is unavailable.

Not covered by automation: rendered text in any language other than English,
glyph coverage and CJK fallback faces, RTL shaping, and clipping of longer
translations. The page export comparison runs in English only and is a regression
check, not a translation review.

## Upstream

The recursion defect is filed as a standalone report at
`third_party/dp_intl/UPSTREAM-REPORT.md`, beside the vendored source rather
than in the shipped documentation, with the reproducer, the measured
thresholds and a suggested bound. It belongs to
upstream, so no patched runtime is maintained here and the pin stays exact.

## Next steps

The ID migration is complete for product call sites. Table-driven text and
format-bearing or plural entries keep the English key, as described under
Message identity; lifting that needs an extractor that follows an ID, or a
replacement format checker.

1. The editor merges Yu Gothic, Meiryo or MS Gothic into each face it loads, and
   Japanese and French render through the shipped catalogues. Clipping of longer
   translations, other scripts and non-default DPI still need a visual pass, and
   an install with none of those three faces stays Latin-only. Do not claim RTL
   support before shaping and layout work exists.
2. Catalogue shipping is automated: the build compiles what `LINGUAS` lists into
   the staged tree, so a new language needs a reviewed `.po` and a line in
   `LINGUAS`. Extend the release process to validate the catalogues it ships.
3. Re-evaluate the plural depth limit if catalogue distribution becomes
   user-driven.
