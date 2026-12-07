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

## Known limitation, and why the source stays unmodified

dp_intl compiles the `Plural-Forms` expression recursively and imposes no
expression depth limit, so a catalogue with a deeply nested plural expression
overflows the stack. Measured: 20 000 nested parentheses load, 60 000 terminate
the process with `STACK_OVERFLOW`, and the crash is not catchable. Expression
error messages also embed the whole offending text.

This is an upstream defect, reported in
[`UPSTREAM-REPORT.md`](UPSTREAM-REPORT.md).
ShaderWall does not patch it. The mitigation is distribution rather than code:
ShaderWall is the sole distributor of its translations, contributions arrive by
pull request, and `validate_locale.cmd` loads every catalogue through this
runtime before packaging. A catalogue that cannot be loaded fails the gate rather
than shipping.

If catalogue distribution ever becomes user-driven, adopt the upstream fix rather
than carrying a patch here.
