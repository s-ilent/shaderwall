const std = @import("std");

const cxx_flags: []const []const u8 = &.{
    "-std=c++17",
    "-DUNICODE",
    "-D_UNICODE",
    "-DWIN32_WINNT=0x0A00",
    "-include",
    "zig-shim.h",
};

const test_flags: []const []const u8 = &.{"-UNDEBUG"};

const windows_libs: []const []const u8 = &.{
    "d3d11", "dxgi", "dcomp", "d3dcompiler_47", "dxguid", "dwmapi",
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

const Program = struct {
    name: []const u8,
    out_name: []const u8,
    sources: []const []const u8,
    flags: []const []const u8 = &.{},
    resources: []const std.Build.LazyPath = &.{},
    gui: bool = false,
    wide_entry: bool = false,
    imgui: bool = false,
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
    return out;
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
    mod.addCSourceFiles(.{ .files = p.sources, .flags = flags });
    mod.addIncludePath(b.path("src"));
    mod.addIncludePath(b.path("."));
    if (p.imgui) mod.addIncludePath(b.path("third_party/imgui"));
    for (windows_libs) |lib| mod.linkSystemLibrary(lib, .{});
    for (p.resources) |res| mod.addObjectFile(res);
    const installed = b.addInstallFileWithDir(exe.getEmittedBin(), p.dir, p.out_name);
    b.getInstallStep().dependOn(&installed.step);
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

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{ .preferred_optimize_mode = .fast });
    const has_imgui = b.option(bool, "imgui", "Build the settings editor and ImGui UI test") orelse false;
    const developer_ui = b.option(bool, "developer-ui", "Enable the settings editor Appearance page") orelse false;

    product(b, target, optimize, .{
        .name = "ShaderWall",
        .out_name = "ShaderWall.exe",
        .sources = &.{"src/main.cpp"},
        .resources = &.{resource(b, null, "src/version.rc")},
        .wide_entry = true,
    });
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
        .resources = &.{ resource(b, "SW_SAVER", "src/version.rc"), resource(b, null, "src/saver.rc") },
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
        });
        const notice = b.addInstallFileWithDir(b.path("third_party/imgui/LICENSE.txt"), .bin, "ShaderWallSettings-ImGui-LICENSE.txt");
        b.getInstallStep().dependOn(&notice.step);
    }

    const plain_tests = [_]struct { name: []const u8, wide: bool }{
        .{ .name = "diagnostic_test", .wide = false },
        .{ .name = "display_color_test", .wide = false },
        .{ .name = "editor_layout_test", .wide = false },
        .{ .name = "editor_test", .wide = false },
        .{ .name = "gallery_test", .wide = false },
        .{ .name = "graph_abi_test", .wide = true },
        .{ .name = "graph_source_test", .wide = false },
        .{ .name = "catalogue_render_test", .wide = false },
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
                .sources = sources,
                .imgui = true,
            });
        }
    }
    testProgram(b, target, optimize, .{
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
    b.getInstallStep().dependOn(&compilerDll.step);
    const shaders = b.addInstallDirectory(.{ .source_dir = b.path("shaders"), .install_dir = .bin, .install_subdir = "shaders" });
    b.getInstallStep().dependOn(&shaders.step);
    // The bundled shader catalogue ships beside the executable, not inside the
    // shaders directory the runtime resolves payloads from.
    const catalog = b.addInstallFileWithDir(b.path("shaders/defaults.toml"), .bin, "defaults.toml");
    b.getInstallStep().dependOn(&catalog.step);
    // Historical payload identities: adopted legacy copies must stay recognisable
    // after a bundled shader is updated.
    const payloadHistory = b.addInstallFileWithDir(b.path("shaders/payload-history.toml"), .bin, "payload-history.toml");
    b.getInstallStep().dependOn(&payloadHistory.step);
    const fixtures = b.addInstallDirectory(.{ .source_dir = b.path("fixtures"), .install_dir = .bin, .install_subdir = "fixtures" });
    b.getInstallStep().dependOn(&fixtures.step);
}
