#pragma once
#include "version.h"
#include "metrics.h"
#include "display_color.h"
#include <cstdio>
#include <stdexcept>
#include <utility>
#include <map>
#include <array>
#include <fstream>
#include <iostream>
#include <filesystem>
#include <cstdint>
struct PhaseReport {
    PhaseSpec spec;
    double duration = 0, pausedSeconds = 0;
    uint64_t presents = 0, missed = 0, skipped = 0, rejected = 0, pending = 0;
    bool complete = false, residentPrimed = false;
    std::array<Series, 5> passGpu{};
    Series gpu, submit, present, interval, power, util, memutil, graphics, memory, pstate, cpu, working, vram;
    double rate() const { return duration > 0 ? presents / duration : na(); }
    std::string json() const {
        std::ostringstream s;
        s.imbue(std::locale::classic());
        s << "{\"kind\":\"" << spec.kind << "\",\"fps\":" << number(spec.fps) << ",\"scale\":" << number(spec.scale) << ",\"repeat\":" << spec.repeat << ",\"config\":" << spec.config << ",\"complete\":" << (complete ? "true" : "false") << ",\"resident_primed\":" << (residentPrimed ? "true" : "false") << ",\"duration_s\":" << number(duration) << ",\"paused_s\":" << number(pausedSeconds) << ",\"presents\":" << presents << ",\"present_rate\":" << number(rate()) << ",\"missed_deadlines\":" << missed << ",\"timing_skipped\":" << skipped << ",\"timing_rejected\":" << rejected << ",\"timing_pending_at_end\":" << pending;
        auto add = [&](const char* n, const Series& a) { s << ",\"" << n << "\":" << a.json(); };
        add("gpu_draw_ms", gpu);
        add("cpu_submit_ms", submit);
        add("present_ms", present);
        add("frame_interval_ms", interval);
        add("board_watts", power);
        add("gpu_util_pct", util);
        add("memory_util_pct", memutil);
        add("graphics_mhz", graphics);
        add("memory_mhz", memory);
        add("pstate", pstate);
        add("process_cpu_one_core_pct", cpu);
        add("working_set_mib", working);
        add("local_vram_mib", vram);
        s << ",\"gpu_pass_ms\":[";
        for (unsigned i = 0; i < 5; ++i) s << (i ? "," : "") << passGpu[i].json();
        s << "]}";
        return s.str();
    }
};
inline std::string jsonstr(const std::string& a) {
    std::string s = "\"";
    for (unsigned char c : a) {
        if (c == '"' || c == '\\') {
            s += '\\';
            s += char(c);
        } else if (c < 32) {
            char b[7];
            std::snprintf(b, sizeof b, "\\u%04x", unsigned(c));
            s += b;
        } else
            s += char(c);
    }
    return s + '"';
}
struct Report {
    std::vector<PhaseReport> phases;
    std::ofstream frames, board;
    std::filesystem::path prefix;
    bool exportFiles;
    int outputWidth = 0, outputHeight = 0;
    std::string shaderPath;
    bool foregroundPause = true;
    swcolor::SurfaceFormat surface = swcolor::SurfaceFormat::SDR8;
    // Requested versus effective transport, retained DXGI format, configured colour space and
    // luminance level. Empty for backends that do not report it, and omitted from the JSON then.
    std::string transport;
    Report(bool files, const std::filesystem::path& p) : prefix(p), exportFiles(files) {
        if (files) {
            auto f = p;
            f += L"-frames.csv";
            auto b = p;
            b += L"-telemetry.csv";
            auto j = p;
            j += L"-summary.json";
            if (std::filesystem::exists(f) || std::filesystem::exists(b) || std::filesystem::exists(j)) throw std::runtime_error("Benchmark output already exists; choose another prefix");
            frames.open(f);
            board.open(b);
            if (!frames || !board) throw std::runtime_error("Cannot open benchmark CSV");
            frames << "phase,frame,event,elapsed_s,gpu_draw_ms,cpu_submit_ms,present_ms,frame_interval_ms,missed_deadlines\n";
            board << "phase,elapsed_s,board_watts,gpu_util_pct,memory_util_pct,graphics_mhz,memory_mhz,pstate,process_cpu_one_core_pct,working_set_mib,local_vram_mib\n";
        }
    }
    int add(PhaseSpec p) {
        PhaseReport r;
        r.spec = std::move(p);
        phases.push_back(std::move(r));
        return int(phases.size() - 1);
    }
    void frame(int p, uint64_t id, double t, double sub, double pres, double interval, unsigned missed) {
        if (p < 0) return;
        auto& r = phases.at(p);
        ++r.presents;
        r.missed += missed;
        r.submit.add(sub);
        r.present.add(pres);
        r.interval.add(interval);
        if (exportFiles) frames << p << ',' << id << ",present," << number(t) << ",," << csvnum(sub) << ',' << csvnum(pres) << ',' << csvnum(interval) << ',' << missed << '\n';
    }
    void gpu(int p, uint64_t id, double ms) {
        if (p < 0) return;
        phases.at(p).gpu.add(ms);
        if (exportFiles) frames << p << ',' << id << ",gpu,," << csvnum(ms) << ",,,,\n";
    }
    void pass_gpu(int p, uint64_t id, unsigned pass, double ms) {
        if (p < 0) return;
        phases.at(p).passGpu.at(pass).add(ms);
        if (exportFiles) frames << p << ',' << id << ",gpu_pass_" << pass << ",," << csvnum(ms) << ",,,,\n";
    }
    void sample(int p, double t, const BoardSample& b, double c, double w, double v) {
        if (p < 0) return;
        auto& r = phases.at(p);
        r.power.add(b.watts);
        r.util.add(b.gpu);
        r.memutil.add(b.mem);
        r.graphics.add(b.graphics);
        r.memory.add(b.memory);
        r.pstate.add(b.pstate);
        r.cpu.add(c);
        r.working.add(w);
        r.vram.add(v);
        if (exportFiles) board << p << ',' << number(t) << ',' << csvnum(b.watts) << ',' << csvnum(b.gpu) << ',' << csvnum(b.mem) << ',' << csvnum(b.graphics) << ',' << csvnum(b.memory) << ',' << csvnum(b.pstate) << ',' << csvnum(c) << ',' << csvnum(w) << ',' << csvnum(v) << '\n';
    }
    void print(int p) {
        const auto& r = phases.at(p);
        std::cout << r.spec.kind << ": " << number(r.rate()) << " presents/s; GPU draw mean/p95 " << number(r.gpu.mean()) << '/' << number(r.gpu.quantile(.95)) << " ms; board mean " << number(r.power.mean()) << " W (n=" << r.power.v.size() << "); paused " << number(r.pausedSeconds) << " s\n";
        std::cout << "  CPU submit/present mean " << number(r.submit.mean()) << '/' << number(r.present.mean()) << " ms; interval p95 " << number(r.interval.quantile(.95)) << " ms; CPU one core " << number(r.cpu.mean()) << "%; WS " << number(r.working.mean()) << " MiB; missed " << r.missed << "; timing skipped/rejected/pending " << r.skipped << '/' << r.rejected << '/' << r.pending << '\n';
        std::cout << "  GPU util " << number(r.util.mean()) << "%; gfx/mem clocks " << number(r.graphics.mean()) << '/' << number(r.memory.mean()) << " MHz; P-state median " << number(r.pstate.quantile(.5)) << "; local VRAM " << number(r.vram.mean()) << " MiB\n";
        for (unsigned i = 0; i < 5; ++i)
            if (!r.passGpu[i].v.empty()) std::cout << "  Pass " << (i == 4 ? "Image" : std::string(1, char('A' + i))) << " GPU draw mean " << number(r.passGpu[i].mean()) << " ms\n";
    }
    void save(const std::string& status, const std::string& pci, bool complete, int warmup, int phaseSeconds) {
        if (!exportFiles) return;
        frames.flush();
        board.flush();
        if (!frames || !board) throw std::runtime_error("CSV write failed");
        auto f = prefix;
        f += L"-summary.json";
        std::ofstream o(f);
        if (!o) throw std::runtime_error("Cannot open summary");
        o << "{\n\"version\":\"" SW_VERSION_LABEL "\",\"complete\":" << (complete ? "true" : "false") << ",\"telemetry_status\":" << jsonstr(status) << ",\"pci\":" << jsonstr(pci) << ",\"output_width\":" << outputWidth << ",\"output_height\":" << outputHeight << ",\"shader_path\":" << jsonstr(shaderPath) << ",\"foreground_pause\":" << (foregroundPause ? "true" : "false") << ",\"output_color_space\":" << jsonstr(surface == swcolor::SurfaceFormat::PQ10 ? "PQ-Rec2020-ST2084" : surface == swcolor::SurfaceFormat::ScRGB16 ? "scRGB-linear-Rec709-80nit"
                                                                                                                                                                                                                                                                                                                                                                                                                               : surface == swcolor::SurfaceFormat::LinearSDR16                                                           ? "scRGB-linear-relative-white-SDR"
                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          : "sRGB-SDR")
          << ",\"swapchain_format\":" << jsonstr(swcolor::fp16_surface(surface) ? "R16G16B16A16_FLOAT" : swcolor::packed_surface(surface) ? "R10G10B10A2_UNORM"
                                                                                                                                          : "B8G8R8A8_UNORM")
          << (transport.empty() ? "" : ",\"transport\":") << (transport.empty() ? "" : jsonstr(transport)) << ",\"warmup_s\":" << warmup << ",\"phase_s\":" << phaseSeconds << ",\"phases\":[\n";
        for (size_t i = 0; i < phases.size(); ++i) o << (i ? ",\n" : "") << phases[i].json();
        o << "\n],\"bracketed_power_deltas\":[";
        bool first = true;
        std::map<std::pair<int, std::string>, Series> deltas;
        for (size_t i = 1; i + 1 < phases.size(); ++i) {
            auto& a = phases[i - 1];
            auto& b = phases[i];
            auto& c = phases[i + 1];
            if (b.spec.kind == "idle" || a.spec.kind != "idle" || c.spec.kind != "idle" || !a.complete || !b.complete || !c.complete || a.spec.config != b.spec.config || c.spec.config != b.spec.config || a.spec.repeat != b.spec.repeat || c.spec.repeat != b.spec.repeat) continue;
            double d = na();
            if (a.pausedSeconds == 0 && b.pausedSeconds == 0 && c.pausedSeconds == 0 && a.power.v.size() >= 3 && b.power.v.size() >= 3 && c.power.v.size() >= 3 && (b.presents > 0 || b.residentPrimed)) d = delta(a.power.mean(), b.power.mean(), c.power.mean());
            deltas[{b.spec.config, b.spec.kind}].add(d);
            o << (first ? "" : ",") << "{\"phase\":" << i << ",\"watts\":" << number(d) << ",\"idle_drift_w\":" << number(c.power.mean() - a.power.mean()) << "}";
            first = false;
        }
        o << "],\n\"delta_by_config\":[";
        first = true;
        for (const auto& kv : deltas) {
            o << (first ? "" : ",") << "{\"config\":" << kv.first.first << ",\"kind\":" << jsonstr(kv.first.second) << ",\"watts\":" << kv.second.json() << "}";
            first = false;
        }
        o << "]\n}\n";
        if (!o) throw std::runtime_error("Summary write failed");
    }
};
