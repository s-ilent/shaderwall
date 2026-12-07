# dp_intl

Pinned, statically linked gettext runtime for the settings editor. It is
compiled into `ShaderWallSettings.exe` and nothing else: the resident engine
and the screensaver must not depend on it, and no new DLL is introduced.

| Field | Value |
|---|---|
| Source | https://github.com/danpla/dp_intl |
| Pin | `724e507cd5a120f7f8a3eb822266086cac746178` |
| Version | 1.0.0 |
| Licence | zlib (see `license.txt`, upstream verbatim) |
| Vendored | `include/`, `src/`, `license.txt` |

## Why it is vendored

ShaderWall uses the GNU gettext ecosystem rather than a private message format:
`xgettext`, `msgmerge` and `msgfmt` from GNU gettext are the authoring tools,
`.po` is the source format and `.mo` is the shipped format. Only the runtime is
vendorable here, and `libintl` is undesirable because its only language switch
is `setlocale`, which would change `LC_NUMERIC` and break number parsing in a
renderer that serialises floating point parameters.

dp_intl keeps language selection independent of the C locale and uses a 64-bit
plural counter on every platform (`libintl` uses 32-bit `unsigned long` on
Windows), so plural forms agree with the catalogue formula on Windows too. It
evaluates the catalogue's own `Plural-Forms` expression, so no plural table is
hardcoded by ShaderWall.

The upstream sources here are unmodified. Do not edit them: a fix belongs to
upstream, or to the adapter in `src/swlocale.h`.

## Updating

Replace the tree from the new upstream tag, keep `license.txt` byte-identical,
update the pin above, and run `verify --full`. Catalogue handling is
security-sensitive: re-run the hostile-input checks in
`docs/LOCALISATION-FOUNDATION.md` before accepting a new pin.

## Known limitation

dp_intl compiles the `Plural-Forms` expression recursively and imposes no
expression depth limit, so a hostile catalogue with a deeply nested plural
expression overflows the stack (measured: fails above roughly 50 000 nested
parentheses while compiling the header). The crash is not catchable. ShaderWall
therefore only loads catalogues from its own installed `locales` directory,
which is populated by a release process that validates them with `msgfmt`
offline. Once upstream bounds the depth this adapter's contract can be
relaxed. See `tools/locale_catalogs.py`.
