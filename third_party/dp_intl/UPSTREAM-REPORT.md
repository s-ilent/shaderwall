# dp_intl: plural expression recursion is unbounded

Upstream report, kept separate from the ShaderWall product documentation. This is
the text intended for https://github.com/danpla/dp_intl/issues and it is not a
ShaderWall change request.

| Field | Value |
|---|---|
| dp_intl version | 1.0.0 |
| Commit | `724e507cd5a120f7f8a3eb822266086cac746178` |
| Component | `src/plural/eval.cpp` (parser and evaluator), `src/plural/tokenizer.cpp` |
| Severity | denial of service, uncatchable crash |
| Found in | ShaderWall localisation L1 candidate review |

## Summary

`plural::Eval` compiles a `Plural-Forms` expression with a recursive Pratt
parser, and `ParsingCtx::addNode` bounds the *node* count at 65535. Parentheses do
not create nodes: `nudLParen` recurses through `parse()` and returns the inner
node. A deeply nested expression therefore costs an unbounded amount of stack
without ever reaching the node limit.

Evaluation is recursive too (`EvalCtx::evalChild` calls `evalFn`), so a deeply
nested tree overflows again on the first `translateN` call.

## Reproducer

Generate a catalogue whose header holds nested parentheses. Any MO writer works;
this is the one used for the measurement:

```python
import struct, pathlib, sys

depth = int(sys.argv[1])
header = ("Content-Type: text/plain; charset=UTF-8\n"
          "Plural-Forms: nplurals=2; plural=" + "(" * depth + "n" + ")" * depth + ";\n")

entries = [(b"wallpaper", b"x")]
orig = [b""] + [e[0] for e in entries]
trans = [header.encode()] + [e[1] for e in entries]
n = len(orig)
data_off = 28 + n * 16
blob, o_tab, t_tab = bytearray(), [], []
for s in orig:
    o_tab.append((len(s), data_off + len(blob))); blob += s + b"\0"
for s in trans:
    t_tab.append((len(s), data_off + len(blob))); blob += s + b"\0"
out = struct.pack("<Iiiiiii", 0x950412de, 0, n, 28, 28 + n * 8, 0, 0)
for l, o in o_tab: out += struct.pack("<ii", l, o)
for l, o in t_tab: out += struct.pack("<ii", l, o)
pathlib.Path("deep%d.mo" % depth).write_bytes(out + blob)
```

Loading it is enough. The crash happens inside the constructor:

```cpp
dp::intl::FileStream stream(path);
dp::intl::Translator<dp::intl::GermanicPluralSpec> translator(stream);
```

## Observed

Measured on Windows 10 x64, both with MSVC 19.4 release and with clang 23
targeting x86_64-windows-gnu at -O2:

| Nesting depth | Result |
|---|---|
| 20 000 | loads |
| 60 000 | process terminates with `STATUS_STACK_BUFFER_OVERRUN` (0xC00000FD) |
| 200 000 | process terminates with `STATUS_STACK_BUFFER_OVERRUN` (0xC00000FD) |

The failure is a stack overflow, so no exception is raised and the caller cannot
recover. A 200 000 deep expression is a 400 KB header inside a 400 KB MO file,
which is far below the 64 MB file limit the parser already enforces.

## Expected

A malformed or hostile catalogue throws `dp::intl::Error`, as it does for every
other bound the parser checks, and the caller can fall back to untranslated
strings.

## Secondary issue: diagnostic length

`tokenize()` keeps a `std::string_view` into the expression for every token, and
the error messages interpolate it, for example:

```cpp
throw Error{"Out of nodes; expression is too complex"};
throw Error{"Trailing \"" + std::string{lastToken.str} + "\" token"};
```

An expression made of a million lone tokens produces a single error string
containing the whole expression. Measured with 200 000 `+n` terms, the thrown
what() was several megabytes, which is enough to flood a log by itself.

## Suggested correction

Both are cheap and local, and neither changes the supported grammar:

1. Bound nesting in `parse()`. Pass a depth argument or keep a depth counter in
   `ParsingCtx` and throw once it exceeds a generous constant, for example 128.
   Valid gettext formulas nest a handful of levels at most, so no real catalogue
   is affected.
2. Bound token count in `tokenize()`, or cap the expression length before
   tokenising, so a compound expression cannot allocate without limit.
3. Truncate `token.str` in error text, for example to 32 bytes with an ellipsis,
   so a diagnostic cannot exceed a sane size.

A depth limit alone also bounds `eval()`, because the tree depth cannot exceed the
parse depth.

## Workaround in ShaderWall

ShaderWall vendors the pinned source unmodified and has not patched this. It loads
catalogues only from its own installed `locales` directory, populated by its
release process, and every catalogue is validated through this same runtime before
packaging. That keeps the exposure at the trusted-asset boundary rather than the
untrusted-input boundary, which is acceptable while ShaderWall is the sole
distributor of its translations. A bound upstream would let that rule be relaxed
later without carrying a patched runtime.
