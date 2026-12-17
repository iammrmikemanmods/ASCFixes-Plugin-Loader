#include "forwarders.h"
#include <windows.h>
#include <bcrypt.h>
#include <filesystem>
#include <string>
#include <vector>
#include "../target.hpp"
namespace fs = std::filesystem;
namespace {
HMODULE systemVersion() {
    static HMODULE version = []() -> HMODULE {
        wchar_t path[MAX_PATH]{};
        UINT n = GetSystemDirectoryW(path, MAX_PATH);
        if (!n || n >= MAX_PATH || wcscat_s(path, L"\\version.dll")) return nullptr;
        return LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    }();
    return version;
}

std::string digest(const fs::path& path) {
    std::vector<UCHAR> buf(256 * 1024);
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    BCRYPT_ALG_HANDLE alg{};
    BCRYPT_HASH_HANDLE hash{};
    UCHAR out[32]{};
    bool ok = BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) &&
              BCRYPT_SUCCESS(BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0));
    while (ok) {
        DWORD read{};
        ok = ReadFile(file, buf.data(), static_cast<DWORD>(buf.size()), &read, nullptr) != FALSE;
        if (!ok || !read) break;
        ok = BCRYPT_SUCCESS(BCryptHashData(hash, buf.data(), read, 0));
    }
    if (ok) ok = BCRYPT_SUCCESS(BCryptFinishHash(hash, out, sizeof(out), 0));
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(file);
    if (!ok) return {};
    std::string str;
    for (auto byte : out) {
        constexpr char hex[] = "0123456789ABCDEF";
        str += hex[byte >> 4]; str += hex[byte & 15];
    }
    return str;
}

void note(const fs::path& root, const std::string& message) {
    OutputDebugStringA(message.c_str());
    FILE* file{};
    if (!_wfopen_s(&file, (root / L"bootstrap.log").c_str(), L"wb")) {
        fprintf(file, "%s\r\n", message.c_str());
        fclose(file);
    }
}

DWORD WINAPI start(void*) noexcept {
    try {
        std::wstring path(32768, 0);
        const auto n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (!n || n >= path.size()) return 0;
        path.resize(n);
        const fs::path exe(path);
        const auto root = exe.parent_path() / target::folder;
        const auto attrs = GetFileAttributesW(root.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY) ||
            (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return 0;
        if (fs::exists(root / L"disabled.txt")) { note(root, "Disabled by disabled.txt"); return 0; }
        const auto hash = digest(exe);
#ifdef ACS_TEST_SHA
        constexpr auto expected = ACS_TEST_SHA;
#else
        constexpr auto expected = target::sha256;
#endif
        if (hash != expected) { note(root, "Unsupported executable SHA-256 " + hash); return 0; }
        const auto lib = root / target::loader;
        const auto attr = GetFileAttributesW(lib.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) {
            note(root, "Missing or invalid loader DLL"); return 0;
        }
        note(root, "Verified " + hash + " / starting loader");
        const auto mod = LoadLibraryExW(lib.c_str(), nullptr,
                                      LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!mod) { note(root, "Loader unavailable, Windows error " + std::to_string(GetLastError())); return 0; }
        using Start = void (WINAPI*)(const wchar_t*, const char*);
        const auto run = reinterpret_cast<Start>(GetProcAddress(mod, "ACSLoaderStart"));
        if (!run) { note(root, "Loader entry point missing"); FreeLibrary(mod); return 0; }
        run(root.c_str(), hash.c_str());
    } catch (...) { OutputDebugStringA("ACSFixes bootstrap failed"); }
    return 0;
}
}

extern "C" DWORD WINAPI InstallA(DWORD f, LPCSTR a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPSTR t, PUINT n) {
    const auto p = reinterpret_cast<decltype(&VerInstallFileA)>(GetProcAddress(systemVersion(),"VerInstallFileA"));
    return p ? p(f,a,b,c,d,e,t,n) : VIF_CANNOTREADSRC;
}
extern "C" DWORD WINAPI InstallW(DWORD f, LPCWSTR a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPWSTR t, PUINT n) {
    const auto p = reinterpret_cast<decltype(&VerInstallFileW)>(GetProcAddress(systemVersion(),"VerInstallFileW"));
    return p ? p(f,a,b,c,d,e,t,n) : VIF_CANNOTREADSRC;
}

BOOL WINAPI DllMain(HMODULE, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        wchar_t exe[1024]{};
        DWORD n = GetModuleFileNameW(nullptr, exe, 1024);
        if (n && n < 1024) {
            const auto name = wcsrchr(exe, L'\\');
            if (name && !_wcsicmp(name + 1, target::executable)) {
                // Never wait under the loader lock or initialise graphics/plugins here.
                if (HANDLE worker = CreateThread(nullptr, 0, start, nullptr, 0, nullptr)) CloseHandle(worker);
            }
        }
    }
    return TRUE;
}
