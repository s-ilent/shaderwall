const std = @import("std");

const cxx_flags: []const []const u8 = &.{
    "-std=c++23",
    "-DUNICODE",
    "-D_UNICODE",
    "-DWIN32_WINNT=0x0A00",
    "-include",
    "zig-shim.h",
};

const test_flags: []const []const u8 = &.{"-UNDEBUG"};

const windows_libs: []const []const u8 = &.{
    "d3d12", "d3d11", "dxgi", "dcomp", "d3dcompiler_47", "dxguid", "dwmapi",
    "user32", "wtsapi32", "psapi", "windowscodecs", "ole32", "shell32",
    "uuid", "advapi32", "pdh", "gdi32", "comdlg32", "imm32",
};

const imgui_sources: []const []const u8 = &.{
    "third_party/imgui/imgui.cpp",
    "third_party/imgui/imgui_draw.cpp",
    "third_party/imgui/imgui_tables.cpp",
    "third_party/imgui/imgui_widgets.cpp",
    "third_party/imgui/backends/imgui_impl_win32.cpp",
    "third_party/imgui/backends/imgui_impl_dx11.cpp",
    "third_party/imgui/misc/cpp/imgui_stdlib.cpp",
};

// Pinned gettext runtime. Compiled into the settings editor only, and always
// statically: a new DLL would be a runtime dependency the resident engine and
// the screensaver must not inherit, and neither of them localises anything yet.
const intl_sources: []const []const u8 = &.{
    "third_party/dp_intl/src/file_stream.cpp",
    "third_party/dp_intl/src/gnu_header.cpp",
    "third_party/dp_intl/src/lang_match.cpp",
    "third_party/dp_intl/src/lang_tag_utils.cpp",
    "third_party/dp_intl/src/message_catalog.cpp",
    "third_party/dp_intl/src/plural/eval.cpp",
    "third_party/dp_intl/src/plural/tokenizer.cpp",
    "third_party/dp_intl/src/str_utils.cpp",
    "third_party/dp_intl/src/utf.cpp",
};

const Program = struct {
    name: []const u8,
    out_name: []const u8,
    sources: []const []const u8,
    flags: []const []const u8 = &.{},
    resources: []const std.Build.LazyPath = &.{},
    gui: bool = false,
    wide_entry: bool = false,
    imgui: bool = false,
    intl: bool = false,
    imgui_archive: ?*std.Build.Step.Compile = null,
    intl_archive: ?*std.Build.Step.Compile = null,
    strip: bool = true,
    dir: std.Build.InstallDir = .bin,
};

fn resource(b: *std.Build, define: ?[]const u8, script: []const u8) std.Build.LazyPath {
    const run = b.addSystemCommand(&.{ "zig", "rc" });
    if (define) |d| {
        run.addArg("/d");
        run.addArg(d);
    }
    run.addArg("/fo");
    const out = run.addOutputFileArg("resource.res");
    run.addFileArg(b.path(script));
    // version.rc includes version.h, so the header is an input of the resource step. Without this
    // declaration the cached .res survives a version bump and the binary metadata goes stale.
    run.addFileInput(b.path("src/version.h"));
    return out;
}

fn withIntl(b: *std.Build, sources: []const []const u8) []const []const u8 {
    const all = b.allocator.alloc([]const u8, sources.len + intl_sources.len) catch @panic("out of memory");
    @memcpy(all[0..sources.len], sources);
    @memcpy(all[sources.len..], intl_sources);
    return all;
}

fn resourceFrom(b: *std.Build, define: ?[]const u8, script: std.Build.LazyPath) std.Build.LazyPath {
    const run = b.addSystemCommand(&.{ "zig", "rc" });
    if (define) |d| {
        run.addArg("/d");
        run.addArg(d);
    }
    run.addArg("/fo");
    const out = run.addOutputFileArg("resource.res");
    run.addFileArg(script);
    return out;
}

// Native surfaces outside the ImGui layer take their text from a compiled
// STRINGTABLE, so the renderer and the screensaver need no gettext runtime. The
// generator reads the official catalogues and writes one block per language; the
// locales directory is a declared dependency, so a changed catalogue rebuilds it.
fn nativeStrings(b: *std.Build) std.Build.LazyPath {
    const run = b.addSystemCommand(&.{ "python", "tools/native_strings.py", "--mode", "rc", "--header" });
    run.addFileArg(b.path("src/native_strings.h"));
    run.addArg("--catalogues");
    run.addDirectoryArg(b.path("locales"));
    run.addArg("--out");
    return run.addOutputFileArg("native_strings.rc");
}

fn addProgram(b: *std.Build, target: std.Build.ResolvedTarget, optimize: std.builtin.Optimize, p: Program) void {
    const mod = b.createModule(.{
        .target = target,
        .optimize = optimize,
        .link_libc = true,
        .link_libcpp = true,
        .strip = p.strip,
    });
    const exe = b.addExecutable(.{
        .name = p.name,
        .root_module = mod,
    });
    exe.subsystem = if (p.gui) .windows else .console;
    exe.mingw_unicode_entry_point = p.wide_entry;
    const flags = b.allocator.alloc([]const u8, cxx_flags.len + p.flags.len) catch @panic("out of memory");
    @memcpy(flags[0..cxx_flags.len], cxx_flags);
    @memcpy(flags[cxx_flags.len..], p.flags);
    mod.addCSourceFiles(.{ .files = if (p.intl and p.intl_archive == null) withIntl(b, p.sources) else p.sources, .flags = flags });
    mod.addIncludePath(b.path("src"));
    mod.addIncludePath(b.path("."));
    if (p.imgui) mod.addIncludePath(b.path("third_party/imgui"));
    if (p.intl) {
        // dp_intl includes its public headers by path and its internals by bare
        // name, so both roots are visible. src comes first, so a product header
        // always wins over a same-named runtime internal.
        mod.addIncludePath(b.path("third_party/dp_intl/include"));
        mod.addIncludePath(b.path("third_party/dp_intl/src"));
    }
    if (p.imgui_archive) |archive| mod.linkLibrary(archive);
    if (p.intl_archive) |archive| mod.linkLibrary(archive);
    for (windows_libs) |lib| mod.linkSystemLibrary(lib, .{});
    for (p.resources) |res| mod.addObjectFile(res);
    const installed = b.addInstallFileWithDir(exe.getEmittedBin(), p.dir, p.out_name);
    b.getInstallStep().dependOn(&installed.step);
    const named = b.step(p.name, b.fmt("Build and install {s}", .{p.out_name}));
    named.dependOn(&installed.step);
}

fn product(b: *std.Build, target: std.Build.ResolvedTarget, optimize: std.builtin.Optimize, p: Program) void {
    addProgram(b, target, optimize, p);
}

fn testProgram(b: *std.Build, target: std.Build.ResolvedTarget, optimize: std.builtin.Optimize, p: Program) void {
    var copy = p;
    copy.dir = .{ .custom = "validation" };
    copy.strip = false;
    const flags = b.allocator.alloc([]const u8, test_flags.len + p.flags.len) catch @panic("out of memory");
    @memcpy(flags[0..test_flags.len], test_flags);
    @memcpy(flags[test_flags.len..], p.flags);
    copy.flags = flags;
    addProgram(b, target, optimize, copy);
}

// Test cohorts use exactly the same C++ flags and include search roots as
// their former per-executable compilation. Products intentionally remain
// unchanged; they use different defines/strip policy. Opt-in for A/B timing.
fn testArchive(b: *std.Build, target: std.Build.ResolvedTarget, optimize: std.builtin.Optimize, name: []const u8, files: []const []const u8, imgui: bool) *std.Build.Step.Compile {
    const mod = b.createModule(.{
        .target = target, .optimize = optimize, .link_libc = true, .link_libcpp = true, .strip = false,
    });
    const flags = b.allocator.alloc([]const u8, cxx_flags.len + test_flags.len) catch @panic("out of memory");
    @memcpy(flags[0..cxx_flags.len], cxx_flags);
    @memcpy(flags[cxx_flags.len..], test_flags);
    mod.addCSourceFiles(.{ .files = files, .flags = flags });
    mod.addIncludePath(b.path("src"));
    mod.addIncludePath(b.path("."));
    if (imgui) {
        mod.addIncludePath(b.path("third_party/imgui"));
    } else {
        mod.addIncludePath(b.path("third_party/dp_intl/include"));
        mod.addIncludePath(b.path("third_party/dp_intl/src"));
    }
    for (windows_libs) |lib| mod.linkSystemLibrary(lib, .{});
    return b.addLibrary(.{ .name = name, .linkage = .static, .root_module = mod });
}

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const assets = b.step("assets", "Stage shared runtime assets and dependencies");
    b.getInstallStep().dependOn(assets);
    const optimize = b.standardOptimizeOption(.{ .preferred_optimize_mode = .fast });
    const has_imgui = b.option(bool, "imgui", "Build the settings editor and ImGui UI test") orelse false;
    const developer_ui = b.option(bool, "developer-ui", "Enable the settings editor Appearance page") orelse false;
    const shared_tests = b.option(bool, "shared-test-libs", "Experimental shared static test archives") orelse false;
    const imgui_archive = if (shared_tests and has_imgui) testArchive(b, target, optimize, "sw_imgui_tests", imgui_sources, true) else null;
    const intl_archive = if (shared_tests) testArchive(b, target, optimize, "sw_intl_tests", intl_sources, false) else null;

    // One generated resource serves every native surface: the tray menu in the
    // engine and the screensaver dialog read the same ids from the same table.
    const nativeResource = resourceFrom(b, null, nativeStrings(b));
    // The production executable carries both backends. Direct3D 12 needs the pinned DXC; without it
    // the product still builds on Direct3D 11 alone, so a plain build has no DXC dependency.
    const dxc_available = b.option(bool, "dxc-experiment", "Compile Direct3D 12 with the pinned DXC") orelse false;
    const production_flags: []const []const u8 = if (dxc_available)
        &.{ "-DSW_D3D12_EXPERIMENT", "-DSW_DXC_EXPERIMENT" }
    else
        &.{};
    product(b, target, optimize, .{
        .name = "ShaderWall",
        .out_name = "ShaderWall.exe",
        .sources = &.{"src/main.cpp"},
        .flags = production_flags,
        .resources = &.{ resource(b, null, "src/version.rc"), nativeResource },
        .wide_entry = true,
    });
    // The Direct3D 12 renderer loads the pinned DXC at run time, so the DLLs belong beside the
    // production executable. Without them the backend reports itself unavailable and the fallback
    // to Direct3D 11 takes over.
    if (dxc_available) {
        assets.dependOn(&b.addInstallFileWithDir(b.path("third_party/dxc/bin/x64/dxcompiler.dll"), .bin, "dxcompiler.dll").step);
        assets.dependOn(&b.addInstallFileWithDir(b.path("third_party/dxc/bin/x64/dxil.dll"), .bin, "dxil.dll").step);
        // The pinned runtime ships with its manifest and notices so a release is reproducible and
        // the licence travels with the binaries.
        assets.dependOn(&b.addInstallFileWithDir(b.path("third_party/dxc/manifest.json"), .bin, "dxc-manifest.json").step);
        assets.dependOn(&b.addInstallFileWithDir(b.path("third_party/dxc/DXC-NOTICES.txt"), .bin, "DXC-NOTICES.txt").step);
    }
    product(b, target, optimize, .{
        .name = "ShaderWallCompile",
        .out_name = "ShaderWallCompile.exe",
        .sources = &.{"src/compile_cli.cpp"},
        .wide_entry = true,
    });
    product(b, target, optimize, .{
        .name = "ShaderWallStartup",
        .out_name = "ShaderWallStartup.exe",
        .sources = &.{"src/startup.cpp"},
        .resources = &.{resource(b, "SW_LAUNCHER", "src/version.rc")},
        .gui = true,
        .wide_entry = true,
    });
    product(b, target, optimize, .{
        .name = "ShaderWallSaver",
        .out_name = "ShaderWall.scr",
        .sources = &.{"src/saver.cpp"},
        .resources = &.{ resource(b, "SW_SAVER", "src/version.rc"), resource(b, null, "src/saver.rc"), nativeResource },
        .gui = true,
        .wide_entry = true,
    });
    if (has_imgui) {
        const settings_sources = b.allocator.alloc([]const u8, 1 + imgui_sources.len) catch @panic("out of memory");
        settings_sources[0] = "src/settings_editor.cpp";
        @memcpy(settings_sources[1..], imgui_sources);
        product(b, target, optimize, .{
            .name = "ShaderWallSettings",
            .out_name = "ShaderWallSettings.exe",
            .sources = settings_sources,
            .flags = if (developer_ui) &.{"-DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD", "-DSW_DEVELOPER_UI"} else &.{"-DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD"},
            .resources = &.{resource(b, "SW_SETTINGS", "src/version.rc")},
            .gui = true,
            .wide_entry = true,
            .imgui = true,
            .intl = true,
        });
        const notice = b.addInstallFileWithDir(b.path("third_party/imgui/LICENSE.txt"), .bin, "ShaderWallSettings-ImGui-LICENSE.txt");
        assets.dependOn(&notice.step);
        // dp_intl is compiled into this executable, so its zlib notice ships
        // beside it rather than only living in the source tree.
        const intlNotice = b.addInstallFileWithDir(b.path("third_party/dp_intl/license.txt"), .bin, "ShaderWallSettings-dp_intl-LICENSE.txt");
        assets.dependOn(&intlNotice.step);
    }

    const plain_tests = [_]struct { name: []const u8, wide: bool }{
        .{ .name = "batch_replay_mock_test", .wide = false },
        .{ .name = "benchmark_identity_test", .wide = false },
        .{ .name = "deployment_names_test", .wide = false },
        .{ .name = "shader_container_test", .wide = false },
        .{ .name = "diagnostic_test", .wide = false },
        .{ .name = "shader_cache_test", .wide = false },
        .{ .name = "readback_batch_test", .wide = false },
        .{ .name = "d3d12_probe", .wide = false },
        .{ .name = "display_color_test", .wide = false },
        .{ .name = "editor_layout_test", .wide = false },
        .{ .name = "editor_test", .wide = false },
        .{ .name = "gallery_test", .wide = false },
        .{ .name = "graph_abi_test", .wide = true },
        .{ .name = "graph_source_test", .wide = false },
        .{ .name = "catalogue_render_test", .wide = false },
        .{ .name = "aurora_parity_test", .wide = false },
        .{ .name = "aurora_star_size_test", .wide = false },
        .{ .name = "aurora_benchmark_test", .wide = false },
        .{ .name = "aurora_banding_test", .wide = false },
        .{ .name = "colour_contract_test", .wide = false },
        .{ .name = "library_seed_test", .wide = false },
        .{ .name = "format_registry_test", .wide = false },
        .{ .name = "graph_inputs_policy_test", .wide = false },
        .{ .name = "graph_inputs_abi_test", .wide = true },
        .{ .name = "culture_abi_test", .wide = true },
        .{ .name = "hdr_abi_test", .wide = true },
        .{ .name = "hdr_portable_test", .wide = false },
        .{ .name = "hdr_swapchain_test", .wide = false },
        .{ .name = "shader_parameters_test", .wide = false },
        .{ .name = "shader_presets_test", .wide = false },
        .{ .name = "shader_output_test", .wide = false },
        .{ .name = "defaults_config_test", .wide = false },
        .{ .name = "package_metadata_test", .wide = false },
        .{ .name = "cursor_policy_test", .wide = false },
        .{ .name = "parameter_migration_test", .wide = false },
        .{ .name = "parameter_profile_test", .wide = false },
        .{ .name = "library_test", .wide = false },
        .{ .name = "upgrade_fixture_test", .wide = false },
        .{ .name = "metrics_test", .wide = false },
        .{ .name = "multi_test", .wide = false },
        .{ .name = "multi_win_test", .wide = false },
        .{ .name = "pacing_test", .wide = false },
        .{ .name = "animation_clock_test", .wide = false },
        .{ .name = "static_policy_test", .wide = false },
        .{ .name = "animation_metadata_test", .wide = false },
        .{ .name = "animation_abi_test", .wide = false },
        .{ .name = "package_test", .wide = false },
        .{ .name = "performance_test", .wide = false },
        .{ .name = "performance_win_test", .wide = false },
        .{ .name = "recovery_win_test", .wide = false },
        .{ .name = "report_graph_test", .wide = false },
        .{ .name = "report_test", .wide = false },
        .{ .name = "resolution_test", .wide = false },
        .{ .name = "saver_test", .wide = false },
        .{ .name = "saver_win_test", .wide = true },
        .{ .name = "settings_test", .wide = false },
        .{ .name = "shader_abi_test", .wide = true },
        .{ .name = "static_reflection_test", .wide = true },
        .{ .name = "static_test", .wide = false },
        .{ .name = "theme_test", .wide = false },
        .{ .name = "ui_layout_test", .wide = false },
        .{ .name = "visibility_test", .wide = false },
        .{ .name = "visibility_win_test", .wide = true },
        .{ .name = "console_unicode_test", .wide = false },
        .{ .name = "corpus_probe", .wide = true },
    };
    for (plain_tests) |t| {
        testProgram(b, target, optimize, .{
            .name = t.name,
            .out_name = b.fmt("{s}.exe", .{t.name}),
            .sources = &.{b.fmt("tests/{s}.cpp", .{t.name})},
            .wide_entry = t.wide,
        });
    }

    if (has_imgui) {
        // The product fixture proves the real editor; the portable fixture proves
        // the layer against a host that shares no model with ShaderWall.
        const ui_tests = [_]struct { name: []const u8, out_name: []const u8 }{
            .{ .name = "ui_imgui_test", .out_name = "ui_imgui_test.exe" },
            .{ .name = "ui_portable_test", .out_name = "ui_portable_test.exe" },
        };
        for (ui_tests) |t| {
            const sources = b.allocator.alloc([]const u8, 1 + imgui_sources.len) catch @panic("out of memory");
            sources[0] = b.fmt("tests/{s}.cpp", .{t.name});
            @memcpy(sources[1..], imgui_sources);
            testProgram(b, target, optimize, .{
                .name = t.name,
                .out_name = t.out_name,
                .sources = if (imgui_archive != null) sources[0..1] else sources,
                .imgui = true,
                .imgui_archive = imgui_archive,
            });
        }
    }
    testProgram(b, target, optimize, .{
        .name = "shader_verify_d3d11",
        .out_name = "shader_verify_d3d11.exe",
        .sources = &.{"tests/shader_verify_test.cpp"},
        .wide_entry = true,
    });
    if (dxc_available) {
        testProgram(b, target, optimize, .{
            .name = "shader_verify_d3d12",
            .out_name = "shader_verify_d3d12.exe",
            .sources = &.{"tests/shader_verify_test.cpp"},
            .flags = &.{ "-DSW_D3D12_EXPERIMENT", "-DSW_DXC_EXPERIMENT", "-DSW_VERIFY_D3D12" },
            .wide_entry = true,
        });
    }
    // Experimental shared WARP session. Do not compile this extra cohort
    // in ordinary builds; qualify both latency and ABI parity first.
    if (b.option(bool, "shared-abi-session", "Experimental shared WARP ABI verification") orelse false) {
        testProgram(b, target, optimize, .{
            .name = "abi_session_test",
            .out_name = "abi_session_test.exe",
            .sources = &.{ "tests/abi_session_test.cpp", "tests/shader_abi_test.cpp",
                "tests/graph_abi_test.cpp", "tests/graph_inputs_abi_test.cpp",
                "tests/culture_abi_test.cpp", "tests/hdr_abi_test.cpp" },
            .flags = &.{"-DSW_VERIFY_ABI_SUITE"},
            .wide_entry = true,
        });
    }
    // Localisation runtime and label identity. The catalogues below are compiled
    // .mo fixtures under tests/locale, because the release gate must not require
    // GNU gettext to be installed in order to run them.
    testProgram(b, target, optimize, .{
        .name = "locale_label_test",
        .out_name = "locale_label_test.exe",
        .sources = &.{"tests/locale_label_test.cpp"},
    });
    testProgram(b, target, optimize, .{
        .name = "locale_test",
        .out_name = "locale_test.exe",
        .sources = &.{"tests/locale_test.cpp"},
        .intl = true,
        .intl_archive = intl_archive,
    });
    testProgram(b, target, optimize, .{
        .name = "language_model_test",
        .out_name = "language_model_test.exe",
        .sources = &.{"tests/language_model_test.cpp"},
        .intl = true,
        .intl_archive = intl_archive,
    });
    // The native string table is a resource, not source: this proves the ids
    // resolve, that English is always present and that an absent language falls
    // back instead of rendering nothing.
    testProgram(b, target, optimize, .{
        .name = "native_strings_test",
        .out_name = "native_strings_test.exe",
        .sources = &.{"tests/native_strings_test.cpp"},
        .resources = &.{nativeResource},
    });
    // Catalogue preflight: every shipped catalogue must load through the parser
    // that reads it, which needs no authoring tool on the build machine.
    testProgram(b, target, optimize, .{
        .name = "locale_catalog_check",
        .out_name = "locale_catalog_check.exe",
        .sources = &.{"tests/locale_catalog_check.cpp"},
        .intl = true,
        .intl_archive = intl_archive,
    });
    // Direct3D 12 exercises the pinned DXC at run time: compilation, DXIL
    // reflection and static classification for both the native wrapper and the
    // graph path. It needs the same flags as the production backend, and the
    // DLLs the build stages beside it.
    // Direct3D 12 exercises the pinned DXC at run time: compilation, DXIL
    // reflection, static classification, LUT sampling and both native and graph
    // rendering. These need the same flags as the production backend, and the
    // DLLs staged beside them.
    if (dxc_available) {
        for ([_][]const u8{ "d3d12_batch_policy_test", "d3d12_editor_policy_test", "d3d12_foundation_test",
            "d3d12_frame_leases_test", "d3d12_graph_layout_test", "d3d12_graph_replay_policy_test",
            "d3d12_graph_test", "d3d12_lut_test", "d3d12_native_layout_test", "d3d12_preview_policy_test",
            "d3d12_preview_test", "d3d12_replay_policy_test", "d3d12_replay_test", "d3d12_root11_policy_test",
            "d3d12_root11_test", "d3d12_shared_policy_test", "d3d12_specialized_root_policy_test",
            "d3d12_specialized_root_test", "dxc_policy_test", "dxc_runtime_test" }) |name| {
            testProgram(b, target, optimize, .{
                .name = name,
                .out_name = b.fmt("{s}.exe", .{name}),
                .sources = &.{b.fmt("tests/{s}.cpp", .{name})},
                .flags = production_flags,
            });
        }
        // The runtime resolves the pinned DXC from the module directory, so the
        // test executables need the same two DLLs beside them as the product.
        for ([_][]const u8{ "dxcompiler.dll", "dxil.dll" }) |dll| {
            const copy = b.addInstallFileWithDir(b.path(b.fmt("third_party/dxc/bin/x64/{s}", .{dll})), .{ .custom = "validation" }, dll);
            assets.dependOn(&copy.step);
        }
    }    testProgram(b, target, optimize, .{
        .name = "saver-integration",
        .out_name = "saver-test.scr",
        .sources = &.{"src/saver.cpp"},
        .flags = &.{ "-UNDEBUG", "-DSW_SAVER_TEST" },
        .resources = &.{ resource(b, "SW_SAVER", "src/version.rc"), resource(b, null, "src/saver.rc") },
        .gui = true,
        .wide_entry = true,
    });

    // Pinned redistributable HLSL compiler. Shipping it is what removes the
    // fxc.exe and Windows SDK requirement from packaged builds and validation.
    const compilerDll = b.addInstallFileWithDir(b.path("third_party/d3dcompiler/d3dcompiler_47.dll"), .bin, "d3dcompiler_47.dll");
    assets.dependOn(&compilerDll.step);
    assets.dependOn(&b.addInstallFileWithDir(b.path("third_party/d3dcompiler/d3dcompiler_47.dll"), .{ .custom = "validation" }, "d3dcompiler_47.dll").step);
    const shaders = b.addInstallDirectory(.{ .source_dir = b.path("shaders"), .install_dir = .bin, .install_subdir = "shaders" });
    assets.dependOn(&shaders.step);
    // The bundled shader catalogue ships beside the executable, not inside the
    // shaders directory the runtime resolves payloads from.
    const catalog = b.addInstallFileWithDir(b.path("shaders/defaults.toml"), .bin, "defaults.toml");
    assets.dependOn(&catalog.step);
    // Historical payload identities: adopted legacy copies must stay recognisable
    // after a bundled shader is updated.
    const payloadHistory = b.addInstallFileWithDir(b.path("shaders/payload-history.toml"), .bin, "payload-history.toml");
    assets.dependOn(&payloadHistory.step);
    const fixtures = b.addInstallDirectory(.{ .source_dir = b.path("fixtures"), .install_dir = .bin, .install_subdir = "fixtures" });
    assets.dependOn(&fixtures.step);
}
