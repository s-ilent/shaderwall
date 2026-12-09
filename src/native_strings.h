#pragma once
// Native UI strings, held in Win32 resources rather than in the ImGui layer.
//
// The resident renderer and the screensaver must not link the gettext runtime, so
// their text arrives as a compiled string table instead: tools/native_strings.py
// reads the official catalogues and emits one STRINGTABLE per language, and
// native_text_win.h loads an entry by id for the application-wide language.
//
// The numeric id is the resource identity. The message id is the gettext key,
// and the English text is the runtime fallback as well as the translator
// reference. Nothing else may key a native string.
//
// Each row is X(name, numeric id, message id, English text).

#define SW_NATIVE_STRINGS(X)                                                                          \
    X(IDS_TRAY_TOOLTIP, 4001, "tray.tooltip", "ShaderWall")                                           \
    X(IDS_TRAY_PAUSE_ALL, 4002, "tray.pause-all", "Pause all wallpapers")                             \
    X(IDS_TRAY_PAUSE_DISPLAY, 4003, "tray.pause-display", "Pause individual display")                 \
    X(IDS_TRAY_RELOAD, 4004, "tray.reload", "Reload shaders")                                         \
    X(IDS_TRAY_RETRY, 4005, "tray.retry", "Retry unavailable displays")                               \
    X(IDS_TRAY_STARTUP, 4006, "tray.startup", "Start at sign-in")                                     \
    X(IDS_TRAY_SETTINGS, 4007, "tray.settings", "Settings...")                                        \
    X(IDS_TRAY_EXIT, 4008, "tray.exit", "Exit ShaderWall")                                            \
    X(IDS_SAVER_CAPTION, 4021, "saver.caption", "ShaderWall screensaver")                             \
    X(IDS_SAVER_SHADER_LABEL, 4022, "saver.shader-label", "Shader (blank = built-in):")               \
    X(IDS_SAVER_BROWSE, 4023, "saver.browse", "Browse...")                                            \
    X(IDS_SAVER_ALLOW_HDR, 4024, "saver.allow-hdr", "Allow HDR when Windows HDR is active")           \
    X(IDS_SAVER_PACKED_HDR, 4025, "saver.packed-hdr", "Prefer packed 10-bit PQ HDR (FP16 fallback)")  \
    X(IDS_SAVER_FPS_LABEL, 4026, "saver.fps-label", "FPS (1-60):")                                    \
    X(IDS_SAVER_SCALE_LABEL, 4027, "saver.scale-label", "Scale (0.1-1):")                             \
    X(IDS_SAVER_NOTE, 4028, "saver.note", "All displays. Trusted shader files only. Preview is SDR.") \
    X(IDS_SAVER_DEFAULTS, 4029, "saver.defaults", "Defaults")                                         \
    X(IDS_SAVER_OK, 4030, "saver.ok", "OK")                                                           \
    X(IDS_SAVER_CANCEL, 4031, "saver.cancel", "Cancel")                                               \
    X(IDS_SAVER_FILTER_SHADERS, 4032, "saver.filter-shaders", "ShaderWall shaders (*.hlsl;*.swg)")    \
    X(IDS_SAVER_FILTER_ALL, 4033, "saver.filter-all", "All files")                                    \
    X(IDS_PREVIEW_CAPTION, 4041, "preview.caption", "ShaderWall (Esc to close preview)")              \
    X(IDS_TRAY_UNAVAILABLE, 4042, "tray.unavailable", "(unavailable)")

#define SW_NATIVE_ID(name, value, msgid, text) name = value,
namespace swnative {
enum Id : unsigned { SW_NATIVE_STRINGS(SW_NATIVE_ID) };
}
#undef SW_NATIVE_ID

// A row table for the consistency test and for the generator's own validation.
#define SW_NATIVE_ROW(name, value, msgid, text) {value, msgid, text},
namespace swnative {
struct Row {
    unsigned id;
    const char* msgid;
    const char* english;
};
inline constexpr Row rows[] = {SW_NATIVE_STRINGS(SW_NATIVE_ROW)};
inline constexpr unsigned rowCount = sizeof(rows) / sizeof(rows[0]);
}
#undef SW_NATIVE_ROW
