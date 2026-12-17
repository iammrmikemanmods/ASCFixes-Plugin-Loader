#pragma once
#include <windows.h>
#include <filesystem>
#include <vector>
#include <fstream>
#include <cstring>

// Read the export table as data so a Unity DLL never runs its DllMain by accident.
// This check is for compatibility. A native plugin is still fully trusted code.
namespace pe {
struct Image {
    std::vector<unsigned char> buf;
    std::vector<IMAGE_SECTION_HEADER> sections;
    template<class T> bool get(size_t offset, T& value) const {
        if (offset > buf.size() || sizeof(T) > buf.size()-offset) return false;
        memcpy(&value, buf.data()+offset, sizeof(T)); return true;
    }
    size_t fileOffset(DWORD rva, size_t length, bool code=false) const {
        for (const auto& s : sections) {
            if (rva < s.VirtualAddress || (code && !(s.Characteristics & IMAGE_SCN_MEM_EXECUTE))) continue;
            const size_t delta = rva - s.VirtualAddress;
            const size_t pos = s.PointerToRawData + delta;
            if (delta + length <= s.SizeOfRawData && pos + length <= buf.size()) return pos;
        }
        return SIZE_MAX;
    }
    const char* check(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        if (!in) return "Cannot read DLL";
        const auto length = in.tellg();
        if (length <= 0 || length > 128 * 1024 * 1024) return "Invalid DLL size";
        buf.resize(static_cast<size_t>(length));
        if (!in.seekg(0).read(reinterpret_cast<char*>(buf.data()),length)) return "Read failed";
        IMAGE_DOS_HEADER dos{};
        IMAGE_NT_HEADERS64 nt{};
        if (!get(0,dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0 ||
            !get(dos.e_lfanew,nt) || nt.Signature != IMAGE_NT_SIGNATURE) return "Invalid PE";
        const auto& fh = nt.FileHeader;
        if (fh.Machine != IMAGE_FILE_MACHINE_AMD64 || !(fh.Characteristics & IMAGE_FILE_DLL) ||
            nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return "Requires an x64 DLL";
        if (fh.SizeOfOptionalHeader != sizeof(IMAGE_OPTIONAL_HEADER64) ||
            !nt.OptionalHeader.NumberOfRvaAndSizes || fh.NumberOfSections > 96) return "Invalid image header";
        sections.resize(fh.NumberOfSections);
        size_t pos = size_t(dos.e_lfanew) + sizeof(nt);
        for (auto& s : sections) {
            if (!get(pos,s)) return "Invalid section table";
            pos += sizeof(s);
        }
        const auto& dir = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
        IMAGE_EXPORT_DIRECTORY table{};
        if (!dir.VirtualAddress || !get(fileOffset(dir.VirtualAddress,sizeof(table)),table) ||
            !table.NumberOfNames || table.NumberOfNames > 65536 || table.NumberOfFunctions > 65536)
            return "No plugin exports";
        auto names = fileOffset(table.AddressOfNames, table.NumberOfNames*4ull);
        auto ords = fileOffset(table.AddressOfNameOrdinals, table.NumberOfNames*2ull);
        auto funcs = fileOffset(table.AddressOfFunctions, table.NumberOfFunctions*4ull);
        if (names==SIZE_MAX || ords==SIZE_MAX || funcs==SIZE_MAX) return "Invalid export table";
        constexpr char entry[] = "ACSPluginStart";
        bool unity = false;
        for (size_t i=0; i<table.NumberOfNames; ++i) {
            DWORD name{};
            if (!get(names + 4*i, name)) return "Invalid export name";
            const auto off = fileOffset(name, sizeof(entry));
            if (off==SIZE_MAX) continue;
            if (memcmp(&buf[off], "ACUPluginStart", sizeof(entry))==0) unity=true;
            if (memcmp(&buf[off],entry,sizeof(entry))) continue;
            WORD ordinal{}; DWORD fn{};
            if (!get(ords+2*i,ordinal) || ordinal>=table.NumberOfFunctions || !get(funcs+4ull*ordinal,fn) ||
                (fn>=dir.VirtualAddress && fn-dir.VirtualAddress<dir.Size) || fileOffset(fn,1,true)==SIZE_MAX)
                return "Invalid plugin entry";
            return nullptr;
        }
        return unity ? "Unity plugin skipped" : "No ACSPluginStart";
    }
};
}
