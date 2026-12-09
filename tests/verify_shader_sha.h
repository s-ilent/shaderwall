#pragma once
// SHA-256 from the platform's established crypto implementation. Windows
// validators already link advapi32. OpenSSL is used ONLY by the portable
// host-side test of the record logic, not by ShaderWall or its Windows build.
#include <stdexcept>
#include <string>
#include <string_view>
#include <filesystem>
#include <fstream>
#include <array>
#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#else
#include <openssl/evp.h>
#endif
namespace swverify {
struct Sha256 {
#ifdef _WIN32
    HCRYPTPROV provider = 0;
    HCRYPTHASH hash = 0;
    Sha256() {
        if (!CryptAcquireContextW(&provider, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) throw std::runtime_error("SHA-256 provider unavailable");
        if (!CryptCreateHash(provider, CALG_SHA_256, 0, 0, &hash)) { CryptReleaseContext(provider, 0); throw std::runtime_error("SHA-256 hash unavailable"); }
    }
    ~Sha256() { CryptDestroyHash(hash); CryptReleaseContext(provider, 0); }
    void add(std::string_view bytes) {
        while (!bytes.empty()) {
            const DWORD count = static_cast<DWORD>(bytes.size() > 1048576 ? 1048576 : bytes.size());
            if (!CryptHashData(hash, reinterpret_cast<const BYTE*>(bytes.data()), count, 0)) throw std::runtime_error("SHA-256 update failed");
            bytes.remove_prefix(count);
        }
    }
    std::array<unsigned char, 32> finish() {
        std::array<unsigned char, 32> result{}; DWORD count = static_cast<DWORD>(result.size());
        if (!CryptGetHashParam(hash, HP_HASHVAL, result.data(), &count, 0) || count != result.size()) throw std::runtime_error("SHA-256 final failed");
        return result;
    }
#else
    EVP_MD_CTX* hash = nullptr;
    Sha256() { hash = EVP_MD_CTX_new(); if (!hash || EVP_DigestInit_ex(hash, EVP_sha256(), nullptr) != 1) { EVP_MD_CTX_free(hash); throw std::runtime_error("SHA-256 init failed"); } }
    ~Sha256() { EVP_MD_CTX_free(hash); }
    void add(std::string_view bytes) { if (EVP_DigestUpdate(hash, bytes.data(), bytes.size()) != 1) throw std::runtime_error("SHA-256 update failed"); }
    std::array<unsigned char, 32> finish() { std::array<unsigned char, 32> result{}; unsigned count = 0; if (EVP_DigestFinal_ex(hash, result.data(), &count) != 1 || count != result.size()) throw std::runtime_error("SHA-256 final failed"); return result; }
#endif
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;
};
inline std::string hex(const std::array<unsigned char, 32>& bytes) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    for (auto b : bytes) { out.push_back(digits[b >> 4]); out.push_back(digits[b & 15]); }
    return out;
}
inline std::string sha256(std::string_view bytes) { Sha256 hash; hash.add(bytes); return hex(hash.finish()); }
inline std::string sha256_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot hash compiler dependency");
    Sha256 hash;
    std::array<char, 65536> buffer{};
    while (in) { in.read(buffer.data(), static_cast<std::streamsize>(buffer.size())); hash.add(std::string_view(buffer.data(), static_cast<size_t>(in.gcount()))); }
    if (!in.eof() || in.bad()) throw std::runtime_error("Cannot hash complete compiler dependency");
    return hex(hash.finish());
}
} // namespace swverify
