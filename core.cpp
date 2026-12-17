#include "core.hpp"
#include "pe.hpp"
#include <algorithm>
#include <fstream>

Loader* app{};
namespace {
bool plain(const fs::path& p, bool directory=false) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_REPARSE_POINT) &&
           ((a & FILE_ATTRIBUTE_DIRECTORY)!=0) == directory;
}
bool same(const fs::path& a, const fs::path& b) { return !_wcsicmp(a.c_str(),b.c_str()); }
void writeLog(const char* text) { if (text) app->log(text); }
HMODULE findPlugin(const wchar_t* name) {
    if (!name) return nullptr;
    std::lock_guard lock(app->gate);
    for (auto& p : app->plugins)
        if (p->module && !p->failed && same(p->path.filename(),name)) return p->module;
    return nullptr;
}
void request(HMODULE module) {
    if (!module) return;
    std::lock_guard lock(app->gate);
    for (auto& p : app->plugins) if (p->module==module && (p->info.flags & ACS_CAN_UNLOAD)) p->unload=true;
}
}
Loader::Loader(const wchar_t* dir, const char* hash) : root(dir), ini(root/L"loader.ini"), digest(hash) {
    cfg.read(ini);
    host={ACS_API, sizeof(ACSHost), root.c_str(), target::game, digest.c_str(), writeLog, findPlugin, request};
}
void Loader::log(const std::string& msg) {
    SYSTEMTIME now{}; GetLocalTime(&now);
    char prefix[48]{};
    sprintf_s(prefix,"%04u-%02u-%02u %02u:%02u:%02u  ",now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond);
    std::lock_guard lock(logGate);
    lines.push_back(prefix + msg.substr(0,4096));
    if (lines.size()>300) lines.pop_front();
    std::ofstream file(root/L"ACSFixes-PluginLoader.log",std::ios::app);
    if (file) file << lines.back() << '\n';
    else OutputDebugStringA(lines.back().c_str());
}
void Settings::read(const fs::path& path) {
    auto read = [&](const wchar_t* key, int d, int low, int high) {
        int n = static_cast<int>(GetPrivateProfileIntW(L"Loader",key,d,path.c_str()));
        return n>=low && n<=high ? n : d;
    };
    menuKey=read(L"MenuKey",VK_INSERT,8,254);
    consoleKey=read(L"ConsoleKey",VK_OEM_3,8,254);
    if (menuKey==consoleKey) consoleKey=menuKey==VK_OEM_3 ? VK_F10 : VK_OEM_3;
    fontSize=read(L"FontSize",16,9,48);
    indicator=read(L"ShowIndicator",1,0,1)!=0;
    autoLoad=read(L"AutoLoad",1,0,1)!=0;
    safe=read(L"SafeMode",0,0,1)!=0;
}
bool Settings::save(const fs::path& path) const {
    auto write = [&](const wchar_t* key,int v) {
        return WritePrivateProfileStringW(L"Loader",key,std::to_wstring(v).c_str(),path.c_str());
    };
    return write(L"MenuKey",menuKey) && write(L"ConsoleKey",consoleKey) &&
        write(L"ShowIndicator",indicator) && write(L"FontSize",fontSize) && write(L"AutoLoad",autoLoad);
}
void Loader::scan() {
    const auto dir = root / L"plugins";
    if (!plain(dir,true)) { log("No regular plugins directory"); return; }
    std::error_code ec;
    std::vector<fs::path> paths;
    for (fs::directory_iterator it(dir,ec), end; !ec && it!=end; it.increment(ec)) {
        const auto& path=it->path();
        if (same(path.extension(),L".dll") && plain(path)) paths.push_back(path);
    }
    if (ec) log("Directory scan incomplete " + std::to_string(ec.value()));
    std::sort(paths.begin(),paths.end(),[](const auto& a,const auto& b){return _wcsicmp(a.c_str(),b.c_str())<0;});
    for (auto& p: plugins) if (!p->module) p->status="Missing";
    for (auto& path: paths) {
        auto it=std::find_if(plugins.begin(),plugins.end(),[&](auto& p){return same(p->path,path);});
        if (it==plugins.end()) {
            auto p=std::make_unique<Entry>();
            p->filename=path.filename().u8string(); p->path=path;
            plugins.push_back(std::move(p)); it=plugins.end()-1;
        }
        auto& p=**it;
        if (p.module) continue;
        p.status="Available";
        if (cfg.safe) p.status="Safe mode";
        else if (fs::exists(path.wstring()+L".disabled")) p.status="Disabled";
        else if (fs::exists(p.marker())) p.status="Previous startup interrupted";
        else if (auto error=pe::Image{}.check(path)) p.status=error;
        log(p.filename+" / "+p.status);
    }
    std::sort(plugins.begin(),plugins.end(),[](const auto& a,const auto& b){
        return _wcsicmp(a->path.c_str(),b->path.c_str())<0;
    });
    log("Scan complete, DLL files found " + std::to_string(paths.size()));
}
void Loader::fail(Entry& p, const char* why) {
    p.status=why; p.failed=true; p.ready=false;
    log(p.filename+" / "+why);
}
void Loader::load(Entry& p) {
    if (cfg.safe || p.module || p.status!="Available") return;
    if (!plain(p.path.parent_path(),true) || !plain(p.path) || fs::exists(p.path.wstring()+L".disabled")) {
        fail(p,"Missing or disabled"); return;
    }
    if (auto why=pe::Image{}.check(p.path)) { fail(p,why); return; }
    auto marker=p.marker();
    HANDLE sentinel=CreateFileW(marker.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (sentinel==INVALID_HANDLE_VALUE) { fail(p,"Cannot create startup marker"); return; }
    CloseHandle(sentinel);
    p.info={}; p.failed=false; p.unload=false; p.separate=false;
    log(p.filename+" / loading");
    HMODULE mod=LoadLibraryExW(p.path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    const DWORD error=GetLastError();
    bool accepted=false;
    try {
        if (!mod) { fail(p,("Load failed, Windows error "+std::to_string(error)).c_str()); }
        else {
            const auto fn=reinterpret_cast<ACSStart>(GetProcAddress(mod,"ACSPluginStart"));
            ACSPlugin info{};
            if (!fn || !fn(&host,&info)) fail(p,"Entry declined");
            else if (info.api!=ACS_API || info.size!=sizeof(ACSPlugin) || !info.name) fail(p,"Incompatible plugin API");
            else if (info.compatible && !info.compatible(&host)) fail(p,"Compatibility check declined");
            else {
                p.module=mod; p.info=info; p.status="Waiting for DX11"; accepted=true;
                log(p.filename+" / compatible");
            }
        }
    } catch (...) { fail(p,"Exception on startup"); }
    if (!accepted) {
        if (mod) FreeLibrary(mod);
        DeleteFileW(marker.c_str());
    } else if (!p.info.ready) DeleteFileW(marker.c_str());
}
void Loader::schedule(Job action,Entry* p) {
    if (job!=Job::none) return;
    job=action; one=p; SetEvent(wake);
}
void Loader::process() {
    std::lock_guard lock(gate);
    auto action=job; job=Job::none;
    if (action==Job::loadOne && one) load(*one);
    if (action==Job::scan || action==Job::loadAll) scan();
    if (action==Job::loadAll) for (auto& p:plugins) load(*p);
}
void Loader::retire(Entry& p) {
    p.unload=false;
    if (!p.module || !(p.info.flags & ACS_CAN_UNLOAD) || p.failed) return;
    try { if (p.info.stop) p.info.stop(); }
    catch (...) { fail(p,"Stop threw, DLL retained"); return; }
    if (!p.ready) DeleteFileW(p.marker().c_str());
    if (!FreeLibrary(p.module)) { fail(p,"Unload failed"); return; }
    p.info={}; p.module=nullptr; p.ready=false; p.status="Available";
    log(p.filename+" / unloaded");
}

extern "C" __declspec(dllexport) void WINAPI ACSLoaderStart(const wchar_t* root,const char* hash) noexcept {
    static std::atomic_bool started=false;
    if (!root || !hash || started.exchange(true)) return;
    try {
        app=new Loader(root,hash); // No DLL teardown work while the process is exiting.
        app->log(std::string("ACSFixes 0.1.0 / ")+target::game+" / "+hash);
        if (!app->wake || !installGraphics()) {app->log("No DX11 integration, plugins inactive"); return;}
        {
            std::lock_guard lock(app->gate);
            app->job=app->cfg.autoLoad ? Job::loadAll : Job::scan;
            app->process();
        }
        while (true) {
            DWORD wait=WaitForSingleObject(app->wake,app->seenPresent ? INFINITE : 30000);
            if (wait==WAIT_FAILED) break;
            if (wait==WAIT_TIMEOUT && !app->seenPresent) app->log("Waiting for the first game Present");
            try { app->process(); } catch (...) { app->log("Plugin scan failed"); }
        }
    } catch (...) { OutputDebugStringA("ACSFixes loader stopped"); }
}
