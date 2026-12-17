#include "ACSPlugin.h"
#include <cstdio>
#include <cstring>
namespace {
const ACSHost* api{};
BOOL display=TRUE;
BOOL compatible(const ACSHost* h) {
    if (strcmp(h->game,"Syndicate")) return FALSE;
    api=h; return TRUE;
}
BOOL ready(const ACSFrame* f) {
    if (!f || !IsWindow(f->window) || !f->swapChain) return FALSE;
    api->log("ACSFixes / first DX11 frame"); return TRUE;
}
void frame(const ACSFrame* f,const ACSGui*) {
    if (f->number==2) api->log("ACSFixes / frame callbacks running");
}
void menu(const ACSFrame* f,const ACSGui* gui) {
    gui->text("Syndicate   /   Loader diagnostics");
    gui->checkbox("Show live details",&display);
    if (display) {
        char line[144]{};
        sprintf_s(line,"%u x %u   |   Frame %llu   |   %s",f->width,f->height,
                  f->number,f->focused ? "Foreground" : "Background");
        gui->text(line);
        sprintf_s(line,"Plugin API %u.%u   |   Build %.16s...",api->api>>16,api->api&65535,api->exeSha256);
        gui->text(line);
        if (gui->button("Write status to console")) api->log(line);
    }
}
void stop() { api->log("ACSFixes / stopped"); api=nullptr; }
}
ACS_PLUGIN {
    if (!host || !out || host->api!=ACS_API || host->size<sizeof(ACSHost)) return FALSE;
    *out={ACS_API,sizeof(ACSPlugin),0x000100,ACS_CAN_UNLOAD,"ACSFixes",compatible,ready,frame,menu,stop};
    return TRUE;
}
