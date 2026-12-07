#include "benchmark_identity.h"
#include <cassert>
#include <iostream>
#include <iterator>
#include <vector>
#include <array>
struct Channel {
    unsigned kind = 1, index = 0, filter = 2, wrap = 0;
};
struct Pass {
    unsigned id = 4, scale = 1000, format = 0, width = 0, height = 0;
    std::array<Channel, 4> channels;
    std::string code = "pixel";
};
struct Asset {
    unsigned kind = 2, flags = 1;
    std::vector<std::string> faces{"texture"};
};
struct Package {
    bool hdr = false;
    std::vector<Pass> passes{Pass{}};
    std::vector<Asset> assets{Asset{}};
};
int main(int argc, char** argv) {
    assert(argc == 2);
    auto root = std::filesystem::path(argv[1]);
    assert(!std::filesystem::exists(root));
    std::filesystem::create_directory(root);
    swbench::record("ignored", "not active");
    {
        swbench::Scope disabled(root / "disabled", false);
        swbench::pixel("ignored");
    }
    assert(std::filesystem::is_empty(root));
    {
        swbench::Scope capture(root / "phase");
        swbench::vertex("vertex", 6);
        swbench::graph(Package{});
        assert(std::filesystem::file_size(root / "phase" / "vertex.bin") == 6);
        assert(std::filesystem::file_size(root / "phase" / "pass-4.bin") == 5);
        assert(std::filesystem::file_size(root / "phase" / "asset-0-0.bin") == 7);
        bool rejected = false;
        try {
            swbench::pixel("again");
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        assert(rejected);
        {
            swbench::Scope nested(root / "other");
            swbench::pixel("nested");
        }
        swbench::record("meta.txt", "outer");
        assert(std::filesystem::exists(root / "phase" / "meta.txt"));
        assert(!std::filesystem::exists(root / "other" / "meta.txt"));
    }
    assert(!swbench::active);
    bool rejected = false;
    try {
        swbench::Scope existing(root / "phase");
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected && !swbench::active);
    std::filesystem::remove_all(root);
    std::cout << "Benchmark identity scope PASS\n";
}
