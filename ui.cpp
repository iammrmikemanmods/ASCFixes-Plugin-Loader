#include "core.hpp"
#include <algorithm>
namespace {
void textLine(const char* s) { if (s) ImGui::TextUnformatted(s); }
BOOL check(const char* s,BOOL* value) {
    bool v=*value!=FALSE;
    bool changed=ImGui::Checkbox(s,&v);
    if (changed) *value=v;
    return changed;
}
BOOL button(const char* s) {return ImGui::Button(s);}
BOOL slider(const char* s,float* v,float a,float b) {
    return ImGui::SliderFloat(s,v,a,b,"%.2f",ImGuiSliderFlags_AlwaysClamp);
}
void hotkey(const char* label,int& key) {
    const int keys[]={VK_INSERT,VK_HOME,VK_END,VK_F6,VK_F7,VK_F8,VK_F9,VK_F10,VK_F11,VK_OEM_3};
    const char* names[]={"Insert","Home","End","F6","F7","F8","F9","F10","F11","OEM 3 / Tilde"};
    int index=-1;
    for (int i=0; i<IM_ARRAYSIZE(keys); ++i) if (keys[i]==key) index=i;
    if (ImGui::Combo(label,&index,names,IM_ARRAYSIZE(names)) && index>=0) key=keys[index];
}
std::string keyName(int vk) {
    char buf[80]{};
    LONG scan=MapVirtualKeyW(vk,MAPVK_VK_TO_VSC_EX);
    LONG param=((scan&255)<<16) | (scan>255 ? (1<<24):0);
    if (GetKeyNameTextA(param,buf,sizeof(buf))) return buf;
    return "VK " + std::to_string(vk);
}
}
void Loader::drawConsole() {
    static char query[160]{};
    static std::deque<std::string> history;
    ImGui::SetNextWindowSize({660,300},ImGuiCond_FirstUseEver);
    if (ImGui::Begin("ACS Console",&console)) {
        if (ImGui::BeginChild("history",{0,-ImGui::GetFrameHeightWithSpacing()},ImGuiChildFlags_Borders)) {
            std::lock_guard lock(logGate);
            for (const auto& line: lines) ImGui::TextUnformatted(line.c_str());
            if (ImGui::GetScrollY()>=ImGui::GetScrollMaxY()-1) ImGui::SetScrollHereY(1);
        }
        ImGui::EndChild();
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputTextWithHint("##command","Type HELP for commands",query,sizeof(query),ImGuiInputTextFlags_EnterReturnsTrue)) {
            std::string command(query); query[0]=0;
            history.push_back(command);
            if (history.size()>40) history.pop_front();
            auto is=[&](const char* s){return !_stricmp(s,command.c_str());};
            if (is("clear")) {std::lock_guard lock(logGate); lines.clear();}
            else if (is("help")) log("HELP   HISTORY   CLEAR   PLUGINS   RESCAN   LOAD");
            else if (is("history")) for (auto& item:history) log("> "+item);
            else if (is("plugins")) for (auto& p:plugins) log(p->filename+" / "+p->status);
            else if (is("rescan")) schedule(Job::scan);
            else if (is("load")) schedule(Job::loadAll);
            else log("Unknown command / "+command);
            ImGui::SetKeyboardFocusHere(-1);
        }
    }
    ImGui::End();
}
void Loader::panel(ACSFrame& f,ACSGui& gui) {
    auto controls=[&](Entry& p){
        if (!p.ready || !p.info.menu) return;
        try { p.info.menu(&f,&gui); } catch (...) { fail(p,"Menu exception"); }
    };
    ImGui::SetNextWindowSize({520,420},ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos({72,72},ImGuiCond_FirstUseEver);
    if (ImGui::Begin(target::title,&menu) && ImGui::BeginTabBar("Tabs")) {
        if (ImGui::BeginTabItem("Main Tab")) {
            if (cfg.safe) ImGui::TextColored({1,.75f,.3f,1},"Safe mode  /  Plugin loading disabled");
            if (ImGui::Button("Update available plugin list")) schedule(Job::scan);
            ImGui::SameLine();
            if (ImGui::Button("Load all nonloaded")) schedule(Job::loadAll);
            ImGui::Separator();
            if (plugins.empty()) ImGui::TextDisabled("No plugins found. Add a compatible DLL to plugins.");
            for (auto& item:plugins) {
                auto& p=*item;
                ImGui::PushID(&p);
                const bool canDraw=p.ready && p.info.menu && !p.separate;
                bool open=ImGui::TreeNodeEx("##item",ImGuiTreeNodeFlags_FramePadding |
                    (canDraw ? 0 : ImGuiTreeNodeFlags_Leaf),"%s",p.filename.c_str());
                ImGui::SameLine(); ImGui::TextDisabled("%s",p.status.c_str());
                if (p.ready && p.info.menu) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Toggle menu")) p.separate=!p.separate;
                }
                if (!p.module && p.status=="Available") {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Load")) schedule(Job::loadOne,&p);
                }
                if (open) {
                    if (p.ready) {
                        ImGui::TextDisabled("%s    v%u.%u.%u",p.info.name,p.info.version>>16,
                            (p.info.version>>8)&255,p.info.version&255);
                        if (p.info.flags & ACS_CAN_UNLOAD) {
                            ImGui::SameLine();
                            if (ImGui::SmallButton("Unload")) p.unload=true;
                        }
                        if (canDraw && !p.separate) controls(p);
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Extra")) {
            ImGui::Text("ACSFixes 0.1.0    /    %s    /    DX11",target::game);
            ImGui::TextDisabled("Executable SHA-256   %.16s...",digest.c_str());
            ImGui::Separator();
            ImGui::Checkbox("Show the text in the top left corner",&cfg.indicator);
            ImGui::Checkbox("Load plugins on startup",&cfg.autoLoad);
            ImGui::SliderInt("Font size",&cfg.fontSize,9,48);
            int oldMenu=cfg.menuKey, oldConsole=cfg.consoleKey;
            hotkey("Menu key",cfg.menuKey); hotkey("Console key",cfg.consoleKey);
            if (cfg.menuKey==cfg.consoleKey) {cfg.menuKey=oldMenu; cfg.consoleKey=oldConsole;}
            if (ImGui::Button("Save Plugin Loader config")) log(cfg.save(ini) ? "Settings saved" : "Settings save failed");
            ImGui::SameLine();
            if (ImGui::Button("Console")) console=!console;
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
    for (auto& p:plugins) if (p->separate && p->ready) {
        ImGui::SetNextWindowSize({450,320},ImGuiCond_FirstUseEver);
        if (ImGui::Begin(p->filename.c_str(),&p->separate)) controls(*p);
        ImGui::End();
    }
}
void Loader::draw(ACSFrame& f) {
    ACSGui gui{textLine,check,button,slider,ImGui::GetCurrentContext(),nullptr,nullptr,nullptr};
    ImGui::GetAllocatorFunctions(&gui.allocate,&gui.deallocate,&gui.allocatorData);
    for (auto& e:plugins) {
        auto& p=*e;
        if (p.unload) {retire(p); continue;}
        if (!p.module || p.failed) continue;
        if (!p.ready) {
            bool ok=false;
            try {ok=!p.info.ready || p.info.ready(&f);}
            catch (...) {fail(p,"Exception during first frame");}
            if (p.info.ready) DeleteFileW(p.marker().c_str());
            if (!ok) { if (!p.failed) fail(p,"Window initialization declined"); continue; }
            p.ready=true; p.status="Active"; log(p.filename+" / active");
        }
        if (p.info.frame) {
            try { p.info.frame(&f,&gui); } catch (...) { fail(p,"Frame exception"); }
        }
    }
    if (cfg.indicator) {
        ImGui::SetNextWindowPos({0,0});
        ImGui::SetNextWindowBgAlpha(.45f);
        if (ImGui::Begin("##status",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_AlwaysAutoResize|
                          ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoFocusOnAppearing)) {
            ImGui::Text("ACSFixes   /   %s opens the menu",keyName(cfg.menuKey).c_str());
        }
        ImGui::End();
    }
    if (menu) panel(f,gui);
    if (console) drawConsole();
}
