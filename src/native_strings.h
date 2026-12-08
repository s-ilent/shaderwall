#pragma once
// Native UI strings, held in Win32 resources rather than in the ImGui layer.
//
// The resident renderer and the screensaver must not link the gettext runtime, so
// their text arrives as a compiled string table instead: tools/native_strings.py
// reads the official catalogues and emits one STRINGTABLE per language, and
// native_text_win.h loads an entry by id for the application-wide language.
//
// The ids below are the stable identity. They never change with the language, and
// nothing else may key a native string. The English text is also the gettext
// msgid, so it must match the catalogue exactly; tools/test_native_strings.py
// fails when the extracted catalogue and this table disagree.
//
// Each row is X(name, numeric id, English text).

#define SW_NATIVE_STRINGS(X)                                                                        \
    X(IDS_TRAY_TOOLTIP, 4001, "ShaderWall")                                                         \
    X(IDS_TRAY_PAUSE_ALL, 4002, "Pause all wallpapers")                                             \
    X(IDS_TRAY_PAUSE_DISPLAY, 4003, "Pause individual display")                                     \
    X(IDS_TRAY_RELOAD, 4004, "Reload shaders")                                                      \
    X(IDS_TRAY_RETRY, 4005, "Retry unavailable displays")                                           \
    X(IDS_TRAY_STARTUP, 4006, "Start at sign-in")                                                   \
    X(IDS_TRAY_SETTINGS, 4007, "Settings...")                                                       \
    X(IDS_TRAY_EXIT, 4008, "Exit ShaderWall")                                                       \
    X(IDS_TRAY_PREVIOUS, 4009, "Previous wallpaper")                                                \
    X(IDS_TRAY_NEXT, 4010, "Next wallpaper")                                                        \
    X(IDS_TRAY_PAUSE_CYCLING, 4011, "Pause wallpaper rotation")                                     \
    X(IDS_TRAY_PLAYBACK_DISPLAY, 4012, "Wallpaper playback by display")                             \
    X(IDS_SAVER_CAPTION, 4021, "ShaderWall screensaver")                                            \
    X(IDS_SAVER_SHADER_LABEL, 4022, "Shader (blank = built-in):")                                   \
    X(IDS_SAVER_BROWSE, 4023, "Browse...")                                                          \
    X(IDS_SAVER_ALLOW_HDR, 4024, "Allow HDR when Windows HDR is active")                            \
    X(IDS_SAVER_PACKED_HDR, 4025, "Prefer packed 10-bit PQ HDR (FP16 fallback)")                    \
    X(IDS_SAVER_FPS_LABEL, 4026, "FPS (1-60):")                                                     \
    X(IDS_SAVER_SCALE_LABEL, 4027, "Scale (0.1-1):")                                                \
    X(IDS_SAVER_NOTE, 4028, "All monitors. Preview uses SDR. Use trusted HLSL, DXBC or SWP files.") \
    X(IDS_SAVER_DEFAULTS, 4029, "Defaults")                                                         \
    X(IDS_SAVER_OK, 4030, "OK")                                                                     \
    X(IDS_SAVER_CANCEL, 4031, "Cancel")                                                             \
    X(IDS_SAVER_FILTER_SHADERS, 4032, "ShaderWall shaders (*.hlsl;*.dxbc;*.swp)")                   \
    X(IDS_SAVER_FILTER_ALL, 4033, "All files")

#define SW_NATIVE_ID(name, value, text) name = value,
namespace swnative {
enum Id : unsigned { SW_NATIVE_STRINGS(SW_NATIVE_ID) };
}
#undef SW_NATIVE_ID

// A row table for the consistency test and for the generator's own validation.
#define SW_NATIVE_ROW(name, value, text) {value, text},
namespace swnative {
struct Row {
    unsigned id;
    const char* english;
};
inline constexpr Row rows[] = {SW_NATIVE_STRINGS(SW_NATIVE_ROW)};
inline constexpr unsigned rowCount = sizeof(rows) / sizeof(rows[0]);
}
#undef SW_NATIVE_ROW
