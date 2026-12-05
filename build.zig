const std = @import("std");

const cxx_flags: []const []const u8 = &.{
    "-std=c++17",
    "-DUNICODE",
    "-D_UNICODE",
    "-DWIN32_WINNT=0x0A00",
    "-include",
    "zig-shim.h",
};

const gui_libs: []const []const u8 = &.{
    "d3d11", "dxgi", "dcomp", "d3dcompiler_47", "dxguid", "dwmapi",
    "user32", "wtsapi32", "psapi", "windowscodecs", "ole32", "shell32",
    "uuid", "advapi32", "pdh", "gdi32", "comdlg32",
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

fn addApp(
    b: *std.Build,
    target: std.Build.ResolvedTarget,
    optimize: std.builtin.Optimize,
    name: []const u8,
    out_name: []const u8,
    sources: []const []const u8,
    libs: []const []const u8,
    resources: []const std.Build.LazyPath,
    extra_flags: []const []const u8,
    with_imgui: bool,
) void {
    const mod = b.createModule(.{
        .target = target,
        .optimize = optimize,
        .link_libc = true,
        .link_libcpp = true,
        .strip = optimize != .debug,
    });
    const exe = b.addExecutable(.{
        .name = name,
        .root_module = mod,
    });
    exe.subsystem = .windows;
    exe.mingw_unicode_entry_point = true;
    const flags = b.allocator.alloc([]const u8, cxx_flags.len + extra_flags.len) catch @panic("out of memory");
    @memcpy(flags[0..cxx_flags.len], cxx_flags);
    @memcpy(flags[cxx_flags.len..], extra_flags);
    mod.addCSourceFiles(.{ .files = sources, .flags = flags });
    mod.addIncludePath(b.path("src"));
    mod.addIncludePath(b.path("."));
    if (with_imgui) mod.addIncludePath(b.path("third_party/imgui"));
    for (libs) |lib| mod.linkSystemLibrary(lib, .{});
    for (resources) |res| mod.addObjectFile(res);
    const installed = b.addInstallFileWithDir(exe.getEmittedBin(), .bin, out_name);
    b.getInstallStep().dependOn(&installed.step);
}

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{ .preferred_optimize_mode = .fast });
    const imgui = "third_party/imgui";

    addApp(b, target, optimize, "ShaderWall", "ShaderWall.exe",
        &.{"src/main.cpp"}, gui_libs,
        &.{resource(b, null, "src/version.rc")}, &.{}, false);
    addApp(b, target, optimize, "ShaderWallStartup", "ShaderWallStartup.exe",
        &.{"src/startup.cpp"}, &.{},
        &.{resource(b, "SW_LAUNCHER", "src/version.rc")}, &.{}, false);
    addApp(b, target, optimize, "ShaderWallSaver", "ShaderWall.scr",
        &.{"src/saver.cpp"}, gui_libs,
        &.{ resource(b, "SW_SAVER", "src/version.rc"), resource(b, null, "src/saver.rc") }, &.{}, false);
    addApp(b, target, optimize, "ShaderWallSettings", "ShaderWallSettings.exe",
        &.{
            "src/settings_editor.cpp",
            imgui ++ "/imgui.cpp",
            imgui ++ "/imgui_draw.cpp",
            imgui ++ "/imgui_tables.cpp",
            imgui ++ "/imgui_widgets.cpp",
            imgui ++ "/backends/imgui_impl_win32.cpp",
            imgui ++ "/backends/imgui_impl_dx11.cpp",
            imgui ++ "/misc/cpp/imgui_stdlib.cpp",
        }, &.{
            "d3d11", "dxgi", "d3dcompiler_47", "user32", "gdi32", "dwmapi",
            "imm32", "shell32", "ole32", "uuid", "advapi32", "windowscodecs",
            "dcomp", "dxguid",
        },
        &.{resource(b, "SW_SETTINGS", "src/version.rc")},
        &.{"-DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD"}, true);
}
