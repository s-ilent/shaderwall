#!/usr/bin/env python3
"""Offline single-pass Shadertoy GLSL -> SPIR-V -> HLSL -> SM5 DXBC.
No network access, shell, or third-party Python modules. Python 3.9+.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import stat
import subprocess
import sys
import tempfile

HEADER = '''#version 450
// ShaderWall ABI: b0 frame, b1 date, b7 display target.
layout(std140, set=0, binding=0) uniform SWFrame {
    vec3 resolution;
    float time;
    vec4 delta_frame_padding;
} sw;
layout(std140, set=0, binding=1) uniform SWDate {
    vec4 date;
} sw_date;
struct DisplayInfo {
    float whiteNits; float peakNits; float headroom; uint hdr;
    uint preview; uint _encoding; uint _lutDomain; uint _wallpaperExposureBits;
};
layout(std140, set=0, binding=7) uniform SWDisplay {
    DisplayInfo info;
} sw_display;
#define iDisplay (sw_display.info)
#define iResolution (sw.resolution)
#define iTime (sw.time)
#define iTimeDelta (sw.delta_frame_padding.x)
#define iFrame (int(floatBitsToUint(sw.delta_frame_padding.y)))
#define iFrameRate (iTimeDelta > 0.0 ? 1.0 / iTimeDelta : 0.0)
#define iDate (sw_date.date)
const vec4 iMouse = vec4(0.0);
const float iSampleRate = 0.0;
const float iChannelTime[4] = float[4](0.0,0.0,0.0,0.0);
const vec3 iChannelResolution[4] = vec3[4](vec3(0),vec3(0),vec3(0),vec3(0));
layout(location=0) out vec4 sw_color;
'''
COLOR_LIBRARY = '''
float swExposureGain() { return 1.0 + uintBitsToFloat(iDisplay._wallpaperExposureBits); }
vec3 swSRGBToLinear(vec3 c) {
    c = clamp(c, 0.0, 1.0);
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
}
vec3 swLinearToSRGB(vec3 c) {
    c = max(c, 0.0);
    return mix(12.92*c, 1.055*pow(c, vec3(1.0/2.4))-0.055, step(0.0031308,c));
}
'''
# D3D11 presentation epilogue. The 80-nit divisor belongs to Windows scRGB.
# Shared host-owned GT7 implementation; included only for HDR Image passes.
def gt7_library():
    source = (Path(__file__).resolve().parents[1] / 'src/gt7_shader.h').read_text(encoding='utf-8')
    common = source.split('R"SWCOMMON(', 1)[1].split(')SWCOMMON"', 1)[0]
    body = source.split('R"SWPQ(', 1)[1].split(')SWPQ"', 1)[0] + common + source.split('R"SWGT7(', 1)[1].split(')SWGT7"', 1)[0]
    return '\n#define SW_LUT_SIZE ' + str(lut_size()) + '\n#define float3 vec3\n' + body + '\n#undef float3\n'

def pq_library():
    source = (Path(__file__).resolve().parents[1] / 'src/gt7_shader.h').read_text(encoding='utf-8')
    body = source.split('R"SWPQ(', 1)[1].split(')SWPQ"', 1)[0]
    return '\n#define float3 vec3\n' + body + '\n#undef float3\n'

# HDR pixel shaders sample the host-baked transform; only the baker evaluates ICtCp.
def lut_size():
    source = (Path(__file__).resolve().parents[1] / 'src/gt7_shader.h').read_text(encoding='utf-8')
    return int(re.search(r'lutSize = (\d+);', source)[1])

def lut_library(gamut="rec709"):
    source = (Path(__file__).resolve().parents[1] / 'src/gt7_shader.h').read_text(encoding='utf-8')
    common = source.split('R"SWCOMMON(', 1)[1].split(')SWCOMMON"', 1)[0]
    size = lut_size()
    slot = 10 if gamut == 'rec709' else 11
    convert = 'swP3LutInput(c,10000.0/w)' if gamut == 'display-p3' else 'c'
    return '\n#define SW_LUT_SIZE ' + str(size) + '\n#define float3 vec3\n' + common + '\n#undef float3\n' + f'\n#define SW_LUT_INPUT(c,w) {convert}\nlayout(set=0, binding={slot}) uniform sampler3D swColorLut;\n' + r'''
vec3 swPresentHDR(vec3 c) {
    float white=swLutWhite(), peak=swLutPeak();
    c=SW_LUT_INPUT(c,white);
    vec3 q=vec3(swLutShapeQuartic(c.r,white),swLutShapeQuartic(c.g,white),swLutShapeQuartic(c.b,white));
    q=(q*(SW_LUT_SIZE-1)+0.5)/SW_LUT_SIZE;
    return swGT7Encode(swGT7Finish(textureLod(swColorLut,q,0.0).rgb*peak,white,peak));
}
#undef SW_LUT_INPUT
'''

SDR_OUTPUT = 'swPresentSDRSRGB(c)'
HDR_OUTPUT = 'swPresentHDR(c.rgb * swExposureGain())'
LINEAR_SDR_OUTPUT = 'swPresentSDRLinear(c)'
SDR_PRESENT_LIBRARY = r'''vec3 swPresentSDRSRGB(vec4 c) {
    if (iDisplay._encoding == 0u && iDisplay._wallpaperExposureBits == 0u) return clamp(c.rgb, 0.0, 1.0);
    vec3 exposed = clamp(swSRGBToLinear(c.rgb) * swExposureGain(),0.0,1.0);
    if (iDisplay._encoding == 3u) return swPresentPQ(exposed);
    return iDisplay._encoding == 2u ? exposed * (iDisplay.whiteNits / 80.0) : (iDisplay._encoding == 1u ? exposed : swLinearToSRGB(exposed));
}
'''
LINEAR_SDR_PRESENT_LIBRARY = r'''vec3 swPresentSDRLinear(vec4 c) {
    vec3 exposed = clamp(clamp(c.rgb,0.0,1.0) * swExposureGain(),0.0,1.0);
    if (iDisplay._encoding == 3u) return swPresentPQ(exposed);
    return iDisplay._encoding == 2u ? exposed * (iDisplay.whiteNits / 80.0) : (iDisplay._encoding == 1u ? exposed : swLinearToSRGB(exposed));
}
'''
FOOTER = '''
void main() {
    vec4 c = vec4(0,0,0,1);
    mainImage(c, vec2(gl_FragCoord.x, iResolution.y - gl_FragCoord.y));
    sw_color = vec4(SW_OUTPUT, 1.0);
}
'''


JSON_MAX_DEPTH = 64


def json_depth_ok(text):
    """Bound nesting before parsing.

    CPython's C scanner parses deeply nested arrays without raising
    RecursionError (verified on 3.15), so relying on that exception alone leaves
    the guard dead. Scan the structure first, ignoring string contents.
    """
    depth = 0
    in_string = False
    escaped = False
    for ch in text:
        if in_string:
            if escaped:
                escaped = False
            elif ch == '\\':
                escaped = True
            elif ch == '"':
                in_string = False
            continue
        if ch == '"':
            in_string = True
        elif ch in '[{':
            depth += 1
            if depth > JSON_MAX_DEPTH:
                raise ValueError('JSON nesting exceeds parser limit')
        elif ch in ']}':
            depth -= 1
    return True


def parse_json(text):
    json_depth_ok(text)
    try:
        return json.loads(text)
    except RecursionError as e:
        raise ValueError('JSON nesting exceeds parser limit') from e


def source_parts(text, kind):
    if kind == 'glsl':
        return '', text
    obj = parse_json(text)
    if isinstance(obj, dict) and 'Shader' in obj:
        obj = obj['Shader']
    if isinstance(obj, list) and len(obj) == 1:
        obj = obj[0]
    if not isinstance(obj, dict) or not isinstance(obj.get('renderpass'), list):
        raise ValueError('Expected a single Shadertoy shader JSON object with renderpass')
    parts = {}
    for p in obj['renderpass']:
        if not isinstance(p, dict):
            raise ValueError('Invalid renderpass entry')
        typ = p.get('type')
        if not isinstance(typ, str) or typ not in ('image', 'common') or typ in parts:
            raise ValueError('Direct import supports one Image and optional Common pass; use tools/pack_wallpaper.py for supported multipass graphs; got %r' % typ)
        if p.get('inputs', []) != []:
            raise ValueError('Direct import has no channels; use tools/pack_wallpaper.py for textures, cubemaps or buffers (audio/keyboard/video not supported)')
        if not isinstance(p.get('code'), str):
            raise ValueError('Pass has no GLSL code')
        parts[typ] = p['code']
    if 'image' not in parts:
        raise ValueError('Missing Image pass')
    return parts.get('common', ''), parts['image']


def source_declarations(source):
    """Read standalone // @shaderwall declarations before shader code.

    Block comments and ordinary Shadertoy comments are not declarations.
    Reject misplaced, duplicate or empty declarations instead of silently
    compiling a shader with a different resource contract.
    """
    source = re.sub(r'\\\r?\n', '', source.removeprefix('\ufeff'))
    declarations = {}
    seen_code = False
    for token in re.finditer(r'/\*.*?\*/|//[^\n]*|[^\s/]+|/', source, re.S):
        text = token.group()
        if text.startswith('/*'):
            continue
        if text.startswith('//'):
            match = re.match(r'//[ \t]*@shaderwall(?:[ \t]+(.*)|$)', text)
            if match:
                if seen_code or source[source.rfind('\n', 0, token.start()) + 1:token.start()].strip():
                    raise ValueError('ShaderWall declaration must precede shader code on its own line')
                fields = (match.group(1) or '').split()
                if fields and fields[0] in ('param', 'preset', 'cursor'):
                    raise ValueError('Configurable GLSL requires a SWP8 package; use tools/pack_wallpaper.py')
                if not fields or fields[0] in declarations:
                    raise ValueError('Empty or duplicate ShaderWall declaration')
                declarations[fields[0]] = fields[1:]
        else:
            seen_code = True
    return declarations


CHANNEL_KEYS = {f'channel{i}' for i in range(4)}


def channel_expectations(declarations):
    """Return explicitly requested sampled encodings, keyed by channel index."""
    result = {}
    for name in CHANNEL_KEYS.intersection(declarations):
        args = declarations[name]
        if len(args) != 1 or args[0] not in ('linear', 'srgb', 'data'):
            raise ValueError(f'Expected @shaderwall {name} linear|srgb|data')
        result[int(name[-1])] = args[0]
    return result


def image_description(source, *, allow_channels=False):
    declarations = source_declarations(source)
    allowed = {'hdr', 'gamut', 'encoding'} | (CHANNEL_KEYS if allow_channels else set())
    if set(declarations) - allowed or declarations.get('hdr', []):
        raise ValueError('Invalid Image declaration (hdr, gamut, encoding or bound channel expectations)')
    if allow_channels:
        channel_expectations(declarations)
    gamut = declarations.get('gamut', ['rec709'])
    encoding = declarations.get('encoding', ['linear'] if 'hdr' in declarations else ['srgb'])
    if len(gamut) != 1 or gamut[0] not in ('rec709', 'rec2020', 'display-p3'):
        raise ValueError('Expected @shaderwall gamut rec709|rec2020|display-p3')
    if 'encoding' in declarations and encoding != ['linear']:
        raise ValueError('Expected @shaderwall encoding linear')
    if gamut != ['rec709'] and 'hdr' not in declarations:
        raise ValueError('Wide gamut currently requires HDR output')
    return 'hdr' in declarations, gamut[0], encoding[0]


def image_hdr(source, *, allow_channels=False):
    return image_description(source, allow_channels=allow_channels)[0]


def image_output(source, *, allow_channels=False):
    authored_hdr, gamut, encoding = image_description(source, allow_channels=allow_channels)
    if authored_hdr:
        return HDR_OUTPUT, pq_library() + lut_library(gamut)
    if encoding == 'linear':
        return LINEAR_SDR_OUTPUT, pq_library() + LINEAR_SDR_PRESENT_LIBRARY
    return SDR_OUTPUT, pq_library() + SDR_PRESENT_LIBRARY


def wrap(text, kind):
    common, image = source_parts(text, kind)
    if source_declarations(common):
        raise ValueError('ShaderWall declarations belong on individual passes, not Common')
    output, library = image_output(image)
    # Strip comments for policy checks, including multiline preprocessor spelling.
    for part in (common, image):
        stripped = re.sub(r'/\*.*?\*/|//[^\n]*', ' ', re.sub(r'\\\r?\n', '', part), flags=re.S)
        if re.search(r'^\s*#\s*(include|version|extension)\b', stripped, re.M):
            raise ValueError('Use Shadertoy mainImage source without #include, #version or #extension')
        if re.search(r'\biChannel[0-3]\b', stripped):
            raise ValueError('Direct GLSL import has no channels; use a Shadertoy JSON package with explicit channel bindings')
    return HEADER + COLOR_LIBRARY + library + '\n#line 1 1\n' + common + '\n#line 1 2\n' + image + '\n#line 1 3\n' + FOOTER.replace('SW_OUTPUT', output)


def resolve(tool, override):
    name = override or tool
    p = Path(name).expanduser()
    found = str(p.resolve()) if p.is_file() else shutil.which(name)
    if not found:
        # ShaderWallCompile ships beside the executable while this script lives in
        # tools/, so look there first; a source tree keeps it under build/bin.
        root = Path(__file__).resolve().parents[1]
        for candidate in (root / name, root / 'build' / 'bin' / name):
            if candidate.is_file():
                found = str(candidate)
                break
    if not found or not Path(found).is_file():
        raise ValueError('Compiler not found: %s; install it or specify the tool path' % name)
    resolved = Path(found).resolve()
    if os.name == 'nt' and resolved.suffix.lower() != '.exe':
        raise ValueError('Expected a native .exe compiler, not a script: ' + str(resolved))
    return resolved


def sha(data):
    return hashlib.sha256(data).hexdigest()


MAX_SOURCE = 8 * 1024 * 1024
MAX_DXBC = 8 * 1024 * 1024
MAX_HLSL = 32 * 1024 * 1024


def read_bounded(path, limit):
    # Read at most the allowed size plus one byte, even if the file grows.
    with path.open('rb') as f:
        info = os.fstat(f.fileno())
        if not stat.S_ISREG(info.st_mode):
            raise ValueError(f'{path.name} is not a regular file')
        if info.st_size > limit:
            raise ValueError(f'{path.name} exceeds {limit} byte limit')
        data = f.read(info.st_size + 1)
    if len(data) != info.st_size:
        raise ValueError(f'{path.name} changed size during read')
    return data


def read_source(path):
    # Match read_text's universal newline handling, including UTF-8 BOMs.
    return read_bounded(path, MAX_SOURCE).decode('utf-8-sig').replace('\r\n', '\n').replace('\r', '\n')


def fingerprint(path):
    digest = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            digest.update(chunk)
    return {'path': str(path), 'sha256': digest.hexdigest()}


def valid_dxbc(data):
    # Structural sanity only; the Windows D3D runtime validates executable bytecode.
    if len(data) < 36 or data[:4] != b'DXBC':
        return False
    size, count = struct.unpack_from('<II', data, 24)
    if size != len(data) or not count or count > (len(data)-32)//4:
        return False
    for i in range(count):
        off, = struct.unpack_from('<I', data, 32+4*i)
        if off < 32+4*count or off+8 > len(data):
            return False
        n, = struct.unpack_from('<I', data, off+4)
        if off+8+n > len(data):
            return False
    return True


def atomic_write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = None
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent, prefix='.shaderwall-', delete=False) as f:
            tmp = Path(f.name)
            f.write(data)
        os.replace(tmp, path)
    finally:
        if tmp is not None:
            tmp.unlink(missing_ok=True)


def run(args, cwd):
    p = subprocess.run([str(x) for x in args], cwd=cwd, stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=45, check=False)
    if p.stdout:
        print(p.stdout.decode(errors='replace').rstrip(), file=sys.stderr)
    if p.returncode:
        raise ValueError('%s failed (exit %d)' % (Path(args[0]).name, p.returncode))


def default_cache():
    if os.environ.get('SHADERWALL_VERIFY_IMPORT_CACHE_MODE') == 'cold':
        return None
    return Path(os.environ.get('LOCALAPPDATA') or os.environ.get('XDG_CACHE_HOME') or Path.home()/'.cache') / 'ShaderWall' / 'compiler-v2'


def compiler_metadata(tools, translate_only=False):
    # Include the wrapper, pipeline and executable bytes, adjacent DLLs (in
    # particular the actual pinned FXC DLL beside ShaderWallCompile.exe), and
    # compiler environment. The gate does not persist this external-tool cache
    # across invocations until its complete dynamic dependency closure is known.
    paths = sorted({p.resolve() for tool in tools for p in Path(tool).parent.iterdir()
                    if p.is_file() and p.suffix.lower() == '.dll'}, key=str)
    context = os.environ.get('SHADERWALL_VERIFY_COMPILER_CONTEXT')
    if not context:
        context = sha(json.dumps(sorted(os.environ.items()), separators=(',', ':')).encode())
    return {'pipeline': sha(Path(__file__).read_bytes()), 'tools': [fingerprint(x) for x in tools],
            'dlls': [fingerprint(x) for x in paths], 'context': context,
            'stage': 'hlsl' if translate_only else 'dxbc'}


def compile_bytes(wrapped, cache, tools, translate_only=False, runner=run, metadata=None, input_schema=None):
    # A package uses the same toolchain snapshot for each of its passes.
    if metadata is None:
        metadata = compiler_metadata(tools, translate_only)
    if input_schema is not None and input_schema.wire:
        # Imported only by the packer path; the isolated legacy compiler stays standalone.
        import shader_metadata as m
        metadata = dict(metadata, shader_input_pipeline=sha(Path(m.__file__).read_bytes()), shader_input_schema=sha(input_schema.wire.encode('utf-8')))
    source = wrapped.encode('utf-8')
    key = sha(json.dumps(metadata, sort_keys=True).encode() + b'\0' + source)
    suffix = '.hlsl' if translate_only else '.dxbc'
    limit = MAX_HLSL if translate_only else MAX_DXBC
    entry = cache / (key + suffix) if cache is not None else None
    checksum = entry.with_suffix(entry.suffix + '.sha256') if entry is not None else None

    def valid(b):
        return bool(b.strip()) if translate_only else valid_dxbc(b)

    if entry is not None:
        try:
            data = read_bounded(entry, limit)
            expected = read_bounded(checksum, 129)
        except (FileNotFoundError, ValueError):
            # A missing or oversized cache entry is a miss, not a compile failure.
            pass
        except OSError as e:
            print('ShaderWall compiler: cache read unavailable: ' + str(e), file=sys.stderr)
        else:
            if valid(data) and expected == (key + ':' + sha(data)).encode('ascii'):
                print('ShaderWall compiler: cache hit ' + key[:12], flush=True)
                return key, data
    with tempfile.TemporaryDirectory(prefix='shaderwall-compile-') as folder:
        d = Path(folder)
        glsl, spv, hlsl, dxbc = [d/n for n in ('input.frag','shader.spv','shader.hlsl','shader.dxbc')]
        glsl.write_bytes(source)
        runner([tools[0], '-V', '--target-env', 'vulkan1.0', '-S', 'frag', '-o', spv, glsl], d)
        runner([tools[1], spv, '--hlsl', '--shader-model', '50', '--output', hlsl], d)
        if input_schema is not None and input_schema.wire:
            remapped = m.remap_hlsl(read_bounded(hlsl, MAX_HLSL).decode('utf-8'), input_schema).encode('utf-8')
            if len(remapped) > MAX_HLSL:
                raise ValueError('Remapped HLSL exceeds size limit')
            hlsl.write_bytes(remapped)
        if not translate_only:
            # The shared compiler frontend applies the same flags the renderer
            # uses, so build and runtime bytecode cannot drift apart.
            runner([tools[2], '--input', hlsl, '--output', dxbc, '--profile', 'ps_5_0', '--name', hlsl.name], d)
        data = read_bounded(hlsl if translate_only else dxbc, limit)
        if not valid(data):
            raise ValueError('Compiler output is not a valid-looking ' + suffix + ' file')
        if entry is not None:
            try:
                atomic_write(entry, data)
                # If interrupted between writes, or two concurrent writers
                # race, a mismatched/missing digest is a miss, never a hit.
                atomic_write(checksum, (key + ':' + sha(data)).encode('ascii'))
            except OSError as e:
                # The cache is optional; the requested output is not.
                print('ShaderWall compiler: cache write unavailable: ' + str(e), file=sys.stderr)
    print('ShaderWall compiler: compiled ' + key[:12], flush=True)
    return key, data


def compile_source(wrapped, output, cache, tools, translate_only=False, runner=run):
    key, data = compile_bytes(wrapped, cache, tools, translate_only, runner)
    atomic_write(output, data)
    return key


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('input', type=Path)
    p.add_argument('--output', '-o', required=True, type=Path)
    p.add_argument('--format', choices=['glsl','json'], help='Override input extension (used by host)')
    p.add_argument('--glslang', default=os.environ.get('SHADERWALL_GLSLANG'))
    p.add_argument('--spirv-cross', default=os.environ.get('SHADERWALL_SPIRV_CROSS'))
    p.add_argument('--compiler', default=os.environ.get('SHADERWALL_COMPILE'), help='Path to ShaderWallCompile.exe')
    p.add_argument('--cache-dir', type=Path, default=default_cache())
    p.add_argument('--no-cache', action='store_true')
    g = p.add_mutually_exclusive_group()
    g.add_argument('--translate-only', action='store_true', help='Emit generated HLSL without compiling it')
    g.add_argument('--wrap-only', action='store_true', help='Emit Vulkan GLSL wrapper, no tools needed')
    a = p.parse_args()
    try:
        if a.input.resolve() == a.output.resolve():
            raise ValueError('Output must differ from input')
        kind = a.format or a.input.suffix.lower().lstrip('.')
        if kind not in ('glsl','json'):
            raise ValueError('Expected .glsl or .json')
        wrapped = wrap(read_source(a.input), kind)
        if a.wrap_only:
            atomic_write(a.output, wrapped.encode())
            return 0
        tools = [resolve('glslangValidator', a.glslang), resolve('spirv-cross', a.spirv_cross)]
        if not a.translate_only:
            tools.append(resolve('ShaderWallCompile.exe', a.compiler))
        compile_source(wrapped, a.output, None if a.no_cache else a.cache_dir, tools, a.translate_only)
        return 0
    except (OSError, ValueError, subprocess.SubprocessError) as e:
        print('ShaderWall compiler: ' + str(e), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
