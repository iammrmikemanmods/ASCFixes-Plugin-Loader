#pragma once
#include "ACSPlugin.h"
#include "../target.hpp"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include <deque>
#include <mutex>
#include <atomic>
#include "imgui.h"
namespace fs = std::filesystem;
struct Entry {
    fs::path path;
    std::string filename, status="Available";
    HMODULE module{};
    ACSPlugin info{};
    bool ready=false, unload=false, separate=false, failed=false;
    fs::path marker() const { return path.wstring()+L".starting"; }
};
struct Settings {
    int menuKey=VK_INSERT, consoleKey=VK_OEM_3, fontSize=16;
    bool indicator=true, autoLoad=true, safe=false;
    void read(const fs::path&);
    bool save(const fs::path&) const;
};
enum class Job { none, scan, loadAll, loadOne };
struct Loader {
    const fs::path root, ini;
    const std::string digest;
    ACSHost host{};
    Settings cfg;
    std::recursive_mutex gate;
    std::mutex logGate;
    std::deque<std::string> lines;
    std::vector<std::unique_ptr<Entry>> plugins;
    bool menu=false, console=false;
    uint64_t frames=0;
    std::atomic_bool seenPresent=false;
    HANDLE wake = CreateEventW(nullptr,FALSE,FALSE,nullptr);
    Job job=Job::none;
    Entry* one{};
    Loader(const wchar_t* dir, const char* hash);
    void log(const std::string&);
    void scan();
    void load(Entry&);
    void schedule(Job,Entry* = nullptr);
    void process();
    void fail(Entry&,const char*);
    void retire(Entry&);
    void draw(ACSFrame&);
    void panel(ACSFrame&,ACSGui&);
    void drawConsole();
};
extern Loader* app;
bool installGraphics();
