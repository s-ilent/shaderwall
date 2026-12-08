const std = @import("std");

const cxx_flags: []const []const u8 = &.{
    "-std=c++23",
    "-DUNICODE",
    "-D_UNICODE",
    "-DWIN32_WINNT=0x0A00",
    "-include",
    "zig-shim.h",
    // toml++ spells its literal operators as operator"" _x, which this Zig clang promotes to an
    // error. The header is vendored and pinned, so the diagnostic is suppressed here instead.
    "-Wno-deprecated-literal-operator",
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
    strip: bool = true,
    dir: std.Build.InstallDir = .bin,
    extra_libs: []const []const u8 = &.{},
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

fn withIntl(b: *std.Build, sources: []const []const u8) []const []const u8 {
    const all = b.allocator.alloc([]const u8, sources.len + intl_sources.len) catch @panic("out of memory");
    @memcpy(all[0..sources.len], sources);
    @memcpy(all[sources.len..], intl_sources);
    return all;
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
    mod.addCSourceFiles(.{ .files = if (p.intl) withIntl(b, p.sources) else p.sources, .flags = flags });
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
    for (windows_libs) |lib| mod.linkSystemLibrary(lib, .{});
    for (p.extra_libs) |lib| mod.linkSystemLibrary(lib, .{});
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

    const d3d12_probe = b.option(bool, "d3d12-probe", "Build experimental D3D12 validators only") orelse false;
    if (d3d12_probe) {
        testProgram(b, target, optimize, .{
            .name = "deployment_names_test",
            .out_name = "deployment_names_test.exe",
            .sources = &.{"tests/deployment_names_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_probe",
            .out_name = "d3d12_probe.exe",
            .sources = &.{"tests/d3d12_probe.cpp"},
            .extra_libs = &.{"d3d12"},
        });
        testProgram(b, target, optimize, .{
            .name = "shader_container_test",
            .out_name = "shader_container_test.exe",
            .sources = &.{"tests/shader_container_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_foundation_test",
            .out_name = "d3d12_foundation_test.exe",
            .sources = &.{"tests/d3d12_foundation_test.cpp"},
            .extra_libs = &.{"d3d12"},
        });
    }

    const d3d12_experiment = b.option(bool, "d3d12-experiment", "Build experimental single-output D3D12 renderer") orelse false;
    if (d3d12_experiment) {
        testProgram(b, target, optimize, .{
            .name = "d3d12_replay_policy_test",
            .out_name = "d3d12_replay_policy_test.exe",
            .sources = &.{"tests/d3d12_replay_policy_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_replay_test",
            .out_name = "d3d12_replay_test.exe",
            .sources = &.{"tests/d3d12_replay_test.cpp"},
            .extra_libs = &.{"d3d12"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_root11_policy_test",
            .out_name = "d3d12_root11_policy_test.exe",
            .sources = &.{"tests/d3d12_root11_policy_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_specialized_root_policy_test",
            .out_name = "d3d12_specialized_root_policy_test.exe",
            .sources = &.{"tests/d3d12_specialized_root_policy_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_graph_replay_policy_test",
            .out_name = "d3d12_graph_replay_policy_test.exe",
            .sources = &.{"tests/d3d12_graph_replay_policy_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_batch_policy_test",
            .out_name = "d3d12_batch_policy_test.exe",
            .sources = &.{"tests/d3d12_batch_policy_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "batch_replay_mock_test",
            .out_name = "batch_replay_mock_test.exe",
            .sources = &.{"tests/batch_replay_mock_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_native_layout_test",
            .out_name = "d3d12_native_layout_test.exe",
            .sources = &.{"tests/d3d12_native_layout_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_root11_test",
            .out_name = "d3d12_root11_test.exe",
            .sources = &.{"tests/d3d12_root11_test.cpp"},
            .extra_libs = &.{"d3d12"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_specialized_root_test",
            .out_name = "d3d12_specialized_root_test.exe",
            .sources = &.{"tests/d3d12_specialized_root_test.cpp"},
            .extra_libs = &.{"d3d12"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_frame_leases_test",
            .out_name = "d3d12_frame_leases_test.exe",
            .sources = &.{"tests/d3d12_frame_leases_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_lut_test",
            .out_name = "d3d12_lut_test.exe",
            .sources = &.{"tests/d3d12_lut_test.cpp"},
            .extra_libs = &.{"d3d12"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_graph_layout_test",
            .out_name = "d3d12_graph_layout_test.exe",
            .sources = &.{"tests/d3d12_graph_layout_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_shared_policy_test",
            .out_name = "d3d12_shared_policy_test.exe",
            .sources = &.{"tests/d3d12_shared_policy_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "benchmark_identity_test",
            .out_name = "benchmark_identity_test.exe",
            .sources = &.{"tests/benchmark_identity_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_graph_test",
            .out_name = "d3d12_graph_test.exe",
            .sources = &.{"tests/d3d12_graph_test.cpp"},
            .extra_libs = &.{"d3d12"},
        });
    }
    // Opt-in comparison product. Provision the pinned archive explicitly; no
    // runtime downloads and no changes to the ordinary release allowlist.
    // Standalone offscreen GPU microbenchmark. No swapchain, composition or controller.
    const gpu_microbench = b.option(bool, "gpu-microbench", "Build the standalone offscreen GPU microbenchmark") orelse false;
    const dxc_experiment = b.option(bool, "dxc-experiment", "Build the SM6 DXC comparison renderer") orelse false;
    if (gpu_microbench) {
        testProgram(b, target, optimize, .{
            .name = "gpu_microbench",
            .out_name = "gpu_microbench.exe",
            .sources = &.{"tests/gpu_microbench.cpp"},
            .flags = if (dxc_experiment) &.{"-DSW_MICROBENCH_DXC"} else &.{},
            .extra_libs = &.{"d3d12"},
        });
    }
    if (dxc_experiment) {
        product(b, target, optimize, .{
            .name = "ShaderWallD3D12DXC",
            .out_name = "ShaderWallD3D12DXC.exe",
            .sources = &.{"src/main.cpp"},
            .flags = &.{"-DSW_D3D12_EXPERIMENT", "-DSW_DXC_EXPERIMENT"},
            .resources = &.{resource(b, null, "src/version.rc")},
            .wide_entry = true,
            .extra_libs = &.{"d3d12"},
        });
        testProgram(b, target, optimize, .{
            .name = "dxc_policy_test",
            .out_name = "dxc_policy_test.exe",
            .sources = &.{"tests/dxc_policy_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_replay_dxc_test",
            .out_name = "d3d12_replay_dxc_test.exe",
            .sources = &.{"tests/d3d12_replay_test.cpp"},
            .flags = &.{"-DSW_DXC_EXPERIMENT"},
            .extra_libs = &.{"d3d12"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_root11_dxc_test",
            .out_name = "d3d12_root11_dxc_test.exe",
            .sources = &.{"tests/d3d12_root11_test.cpp"},
            .flags = &.{"-DSW_DXC_EXPERIMENT"},
            .extra_libs = &.{"d3d12"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_specialized_root_dxc_test",
            .out_name = "d3d12_specialized_root_dxc_test.exe",
            .sources = &.{"tests/d3d12_specialized_root_test.cpp"},
            .flags = &.{"-DSW_DXC_EXPERIMENT"},
            .extra_libs = &.{"d3d12"},
        });
        testProgram(b, target, optimize, .{
            .name = "dxc_runtime_test",
            .out_name = "dxc_runtime_test.exe",
            .sources = &.{"tests/dxc_runtime_test.cpp"},
            .flags = &.{"-DSW_DXC_EXPERIMENT"},
            .extra_libs = &.{"d3d12"},
        });
        for ([_]std.Build.InstallDir{ .bin, .{ .custom = "validation" } }) |dir| {
            for ([_][]const u8{ "dxcompiler.dll", "dxil.dll" }) |name| {
                const src = b.fmt("third_party/dxc/bin/x64/{s}", .{name});
                const install = b.addInstallFileWithDir(b.path(src), dir, name);
                b.getInstallStep().dependOn(&install.step);
            }
            const notice = b.addInstallFileWithDir(b.path("third_party/dxc/DXC-NOTICES.txt"), dir, "DXC-NOTICES.txt");
            b.getInstallStep().dependOn(&notice.step);
            const manifest = b.addInstallFileWithDir(b.path("third_party/dxc/manifest.json"), dir, "DXC-manifest.json");
            b.getInstallStep().dependOn(&manifest.step);
        }
    }
    // The production executable carries both backends when the pinned DXC is provisioned, and
    // still builds on Direct3D 11 alone without it, so the default build and the release gate do
    // not depend on the DXC package.
    const production_flags: []const []const u8 = if (dxc_experiment)
        &.{ "-DSW_D3D12_EXPERIMENT", "-DSW_DXC_EXPERIMENT" }
    else if (d3d12_experiment)
        &.{"-DSW_D3D12_EXPERIMENT"}
    else
        &.{};
    product(b, target, optimize, .{
        .name = "ShaderWall",
        .out_name = "ShaderWall.exe",
        .sources = &.{"src/main.cpp"},
        .flags = production_flags,
        .resources = &.{resource(b, null, "src/version.rc")},
        .wide_entry = true,
        .extra_libs = if (d3d12_experiment or dxc_experiment) &.{"d3d12"} else &.{},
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
    const d3d12_consumers = b.option(bool, "d3d12-consumers", "Build experimental D3D12 saver and editor wallpaper previews") orelse false;
    if (d3d12_consumers) {
        product(b, target, optimize, .{
            .name = "ShaderWallD3D12Saver",
            .out_name = "ShaderWallD3D12.scr",
            .sources = &.{"src/saver.cpp"},
            .flags = &.{"-DSW_D3D12_CONSUMERS"},
            .resources = &.{ resource(b, "SW_SAVER", "src/version.rc"), resource(b, null, "src/saver.rc") },
            .gui = true,
            .wide_entry = true,
            .extra_libs = &.{"d3d12"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_preview_policy_test",
            .out_name = "d3d12_preview_policy_test.exe",
            .sources = &.{"tests/d3d12_preview_policy_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_preview_test",
            .out_name = "d3d12_preview_test.exe",
            .sources = &.{"tests/d3d12_preview_test.cpp"},
            .extra_libs = &.{"d3d12"},
        });
    }
    const native_editor = b.option(bool, "d3d12-native-editor", "Build the experimental native DX12 ImGui editor") orelse false;
    if (native_editor and !has_imgui) @panic("d3d12-native-editor requires -Dimgui=true");
    if (native_editor and !d3d12_consumers) @panic("d3d12-native-editor requires -Dd3d12-consumers=true");
    if (native_editor) {
        testProgram(b, target, optimize, .{
            .name = "d3d12_editor_policy_test", .out_name = "d3d12_editor_policy_test.exe",
            .sources = &.{"tests/d3d12_editor_policy_test.cpp"},
        });
    }
    if (d3d12_consumers and dxc_experiment) {
        product(b, target, optimize, .{
            .name = "ShaderWallD3D12DXCSaver", .out_name = "ShaderWallD3D12DXC.scr",
            .sources = &.{"src/saver.cpp"}, .flags = &.{"-DSW_D3D12_CONSUMERS", "-DSW_DXC_EXPERIMENT"},
            .resources = &.{ resource(b, "SW_SAVER", "src/version.rc"), resource(b, null, "src/saver.rc") },
            .gui = true, .wide_entry = true, .extra_libs = &.{"d3d12"},
        });
    }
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
        if (d3d12_consumers) {
            product(b, target, optimize, .{
                .name = "ShaderWallSettingsD3D12",
                .out_name = "ShaderWallSettingsD3D12.exe",
                .sources = settings_sources,
                .flags = if (developer_ui) &.{"-DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD", "-DSW_DEVELOPER_UI", "-DSW_D3D12_EDITOR_PREVIEW"} else &.{"-DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD", "-DSW_D3D12_EDITOR_PREVIEW"},
                .resources = &.{resource(b, "SW_SETTINGS", "src/version.rc")},
                .gui = true,
                .wide_entry = true,
                .imgui = true,
                .intl = true,
                .extra_libs = &.{"d3d12"},
            });
        }
        if (native_editor) {
            const native_sources = b.allocator.alloc([]const u8, settings_sources.len) catch @panic("out of memory");
            for (settings_sources, 0..) |source, i| {
                native_sources[i] = if (std.mem.eql(u8, source, "third_party/imgui/backends/imgui_impl_dx11.cpp")) "third_party/imgui/backends/imgui_impl_dx12.cpp" else source;
            }
            product(b, target, optimize, .{
                .name = "ShaderWallSettingsNative12", .out_name = "ShaderWallSettingsNative12.exe",
                .sources = native_sources,
                .flags = if (developer_ui) &.{"-DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD", "-DSW_DEVELOPER_UI", "-DSW_D3D12_EDITOR_PREVIEW", "-DSW_D3D12_EDITOR_NATIVE"} else &.{"-DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD", "-DSW_D3D12_EDITOR_PREVIEW", "-DSW_D3D12_EDITOR_NATIVE"},
                .resources = &.{resource(b, "SW_SETTINGS", "src/version.rc")},
                .gui = true, .wide_entry = true, .imgui = true, .intl = true, .extra_libs = &.{"d3d12"},
            });
            if (dxc_experiment) {
                product(b, target, optimize, .{
                    .name = "ShaderWallSettingsNative12DXC", .out_name = "ShaderWallSettingsNative12DXC.exe",
                    .sources = native_sources,
                    .flags = if (developer_ui) &.{"-DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD", "-DSW_DEVELOPER_UI", "-DSW_D3D12_EDITOR_PREVIEW", "-DSW_D3D12_EDITOR_NATIVE", "-DSW_DXC_EXPERIMENT"} else &.{"-DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD", "-DSW_D3D12_EDITOR_PREVIEW", "-DSW_D3D12_EDITOR_NATIVE", "-DSW_DXC_EXPERIMENT"},
                    .resources = &.{resource(b, "SW_SETTINGS", "src/version.rc")},
                    .gui = true, .wide_entry = true, .imgui = true, .intl = true, .extra_libs = &.{"d3d12"},
                });
            }
        }
        const notice = b.addInstallFileWithDir(b.path("third_party/imgui/LICENSE.txt"), .bin, "ShaderWallSettings-ImGui-LICENSE.txt");
        b.getInstallStep().dependOn(&notice.step);
        // dp_intl is compiled into this executable, so its zlib notice ships
        // beside it rather than only living in the source tree.
        const intlNotice = b.addInstallFileWithDir(b.path("third_party/dp_intl/license.txt"), .bin, "ShaderWallSettings-dp_intl-LICENSE.txt");
        b.getInstallStep().dependOn(&intlNotice.step);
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
                .sources = sources,
                .imgui = true,
            });
        }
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
    });
    testProgram(b, target, optimize, .{
        .name = "language_model_test",
        .out_name = "language_model_test.exe",
        .sources = &.{"tests/language_model_test.cpp"},
        .intl = true,
    });
    // Catalogue preflight: every shipped catalogue must load through the parser
    // that reads it, which needs no authoring tool on the build machine.
    testProgram(b, target, optimize, .{
        .name = "locale_catalog_check",
        .out_name = "locale_catalog_check.exe",
        .sources = &.{"tests/locale_catalog_check.cpp"},
        .intl = true,
    });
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
