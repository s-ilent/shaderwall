#include "shader_container.h"
#include <cassert>
#include <iostream>
#include <string>
using swshader::Container;
using swshader::container;
static void put(std::string& b, size_t off, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) b[off + i] = static_cast<char>(v >> (8 * i));
}
static std::string sample(const char* tag) {
    std::string b(48, '\0');
    b.replace(0, 4, "DXBC");
    put(b, 20, 1);
    put(b, 24, 48);
    put(b, 28, 1);
    put(b, 32, 36);
    b.replace(36, 4, tag);
    put(b, 40, 4);
    return b;
}
int main() {
    for (const char* tag : {"SHDR", "SHEX", "DXIL"}) {
        const auto b = sample(tag);
        assert(container(b) == (std::string_view(tag) == "DXIL" ? Container::Dxil : Container::Dxbc));
        for (size_t i = 0; i < b.size(); ++i) assert(container(std::string_view(b).substr(0, i)) == Container::Invalid);
    }
    assert(container(sample("RDEF")) == Container::Invalid);
    auto b = sample("DXIL");
    put(b, 28, 0xffffffffu);
    assert(container(b) == Container::Invalid);
    b = sample("DXIL");
    put(b, 32, 0xffffffffu);
    assert(container(b) == Container::Invalid);
    put(b, 32, 32);
    assert(container(b) == Container::Invalid);
    put(b, 32, 37);
    assert(container(b) == Container::Invalid);
    put(b, 32, 36);
    put(b, 40, 0xffffffffu);
    assert(container(b) == Container::Invalid);
    b = sample("DXIL");
    b.resize(60);
    put(b, 24, 60);
    put(b, 28, 2);
    put(b, 32, 40);
    put(b, 36, 48);
    b.replace(40, 4, "DXIL");
    put(b, 44, 0);
    b.replace(48, 4, "SHEX");
    put(b, 52, 4);
    assert(container(b) == Container::Invalid);
    b.replace(48, 4, "DXIL");
    assert(container(b) == Container::Invalid);
    // The header length is authoritative: padding past the declared size is still a valid container,
    // and a declared size below the header or past the buffer is not.
    b = sample("DXIL");
    b.resize(64, '\0');
    assert(container(b) == Container::Dxil);
    put(b, 24, 32);
    assert(container(b) == Container::Invalid);
    put(b, 24, 200);
    assert(container(b) == Container::Invalid);
    std::cout << "PASS: DXBC/DXIL container classification and bounds\n";
}
