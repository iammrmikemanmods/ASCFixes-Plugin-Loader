#include "core.hpp"
#include <d3d11_1.h>
#include <wrl/client.h>
#include <array>
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND,UINT,WPARAM,LPARAM);
using Microsoft::WRL::ComPtr;
namespace {
using Present=HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain*,UINT,UINT);
std::atomic<Present> original{};
std::atomic_bool broken{};
thread_local bool rendering=false;
constexpr wchar_t prevName[]=L"ACSFixes.DX11.previous.1";
struct Input {
    std::mutex mutex;
    std::deque<MSG> pending;
    std::atomic<HWND> window{};
    std::atomic_bool capture{};
    std::atomic_int menuKey=VK_INSERT,consoleKey=VK_OEM_3;
    void consume() {
        std::deque<MSG> batch;
        { std::lock_guard guard(mutex); batch.swap(pending); }
        for (const auto& e:batch) {
            if (e.hwnd!=window) continue;
            if (e.message==WM_KEYDOWN && !(e.lParam & (1LL<<30))) {
                if (e.wParam==static_cast<WPARAM>(app->cfg.menuKey)) {
                    app->menu=!app->menu;
                    app->log(app->menu ? "Menu open" : "Menu closed"); continue;
                }
                if (e.wParam==static_cast<WPARAM>(app->cfg.consoleKey)) {
                    app->console=!app->console;
                    app->log(app->console ? "Console open" : "Console closed"); continue;
                }
            }
            ImGui_ImplWin32_WndProcHandler(e.hwnd,e.message,e.wParam,e.lParam);
        }
    }
};
Input* input{};
LRESULT CALLBACK events(HWND w,UINT msg,WPARAM key,LPARAM data) {
    const auto prev=reinterpret_cast<WNDPROC>(GetPropW(w,prevName));
    if (!prev) return DefWindowProcW(w,msg,key,data);
    if (msg==WM_NCDESTROY) {
        RemovePropW(w,prevName);
        if (input->window==w) input->window=nullptr;
    }
    if (!broken && w==input->window) {
        const bool keys=msg>=WM_KEYFIRST && msg<=WM_KEYLAST;
        const bool mouse=msg>=WM_MOUSEFIRST && msg<=WM_MOUSELAST;
        const bool hot=(msg==WM_KEYDOWN || msg==WM_KEYUP) &&
            (key==static_cast<WPARAM>(input->menuKey.load()) || key==static_cast<WPARAM>(input->consoleKey.load()));
        if (hot || (input->capture && (keys || mouse)) || msg==WM_SETFOCUS || msg==WM_KILLFOCUS) {
            std::lock_guard guard(input->mutex);
            if (input->pending.size()<1024) input->pending.push_back({w,msg,key,data});
        }
        if (hot || (input->capture && (mouse || (keys && msg!=WM_SYSKEYDOWN && msg!=WM_SYSKEYUP)))) return 0;
    }
    return CallWindowProcW(prev,w,msg,key,data);
}
bool listen(HWND w) {
    if (GetPropW(w,prevName)) return true;
    const LONG_PTR old=GetWindowLongPtrW(w,GWLP_WNDPROC);
    if (!old || !SetPropW(w,prevName,reinterpret_cast<HANDLE>(old))) return false;
    const auto prev=SetWindowLongPtrW(w,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(events));
    if (!prev) {RemovePropW(w,prevName); return false;}
    if (prev!=old) SetPropW(w,prevName,reinterpret_cast<HANDLE>(prev));
    return true;
}

struct Renderer {
    HWND window{};
    ComPtr<ID3D11Device1> device;
    ComPtr<ID3D11DeviceContext1> context;
    ComPtr<ID3DDeviceContextState> state;
    bool platform=false,backend=false;
    void reset() {
        input->capture=false; input->window=nullptr;
        if (backend) ImGui_ImplDX11_Shutdown();
        if (platform) ImGui_ImplWin32_Shutdown();
        if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
        state.Reset(); context.Reset(); device.Reset(); platform=backend=false; window=nullptr;
    }
    bool init(HWND w,ID3D11Device1* dev) {
        reset();
        device=dev;
        device->GetImmediateContext1(&context);
        const auto feature=device->GetFeatureLevel();
        if (!context || FAILED(device->CreateDeviceContextState(0,&feature,1,D3D11_SDK_VERSION,
            __uuidof(ID3D11Device),nullptr,&state))) return false;
        IMGUI_CHECKVERSION(); ImGui::CreateContext();
        auto& io=ImGui::GetIO();
        io.IniFilename=nullptr; io.LogFilename=nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NavEnableKeyboard;
        io.ConfigErrorRecoveryEnableAssert=false;
        ImFontConfig font{}; font.SizePixels=16; io.Fonts->AddFontDefault(&font);
        ImGui::StyleColorsDark();
        ImGui::GetStyle().WindowRounding=5;
        platform=ImGui_ImplWin32_Init(w);
        backend=platform && ImGui_ImplDX11_Init(device.Get(),context.Get());
        if (!backend || !listen(w)) return false;
        window=w; input->window=w;
        app->log("DX11 window ready");
        return true;
    }
    void frame(IDXGISwapChain* chain) {
        std::unique_lock guard(app->gate,std::try_to_lock);
        if (!guard) return;
        DXGI_SWAP_CHAIN_DESC desc{};
        if (FAILED(chain->GetDesc(&desc))) return;
        HWND w=desc.OutputWindow;
        DWORD pid{};
        RECT rc{};
        if (!w || !GetWindowThreadProcessId(w,&pid) || pid!=GetCurrentProcessId() ||
            !GetClientRect(w,&rc) || rc.right<320 || rc.bottom<180 || IsIconic(w) ||
            GetAncestor(w,GA_ROOT)!=w || (window && w!=window && IsWindow(window) && IsWindowVisible(window))) return;
        ComPtr<ID3D11Device1> dev;
        if (FAILED(chain->GetDevice(IID_PPV_ARGS(&dev)))) return;
        if (w!=window || dev.Get()!=device.Get() || !input->window) {
            if (!init(w,dev.Get())) {
                reset(); broken=true; app->log("Overlay initialization failed, forwarding Present only"); return;
            }
        }
        ComPtr<ID3D11Texture2D> back;
        if (FAILED(chain->GetBuffer(0,IID_PPV_ARGS(&back)))) return;
        D3D11_TEXTURE2D_DESC info{}; back->GetDesc(&info);
        if (!info.Width || !info.Height) return;
        app->seenPresent=true;
        input->consume();
        auto& io=ImGui::GetIO();
        io.MouseDrawCursor=app->menu || app->console;
        io.FontGlobalScale=app->cfg.fontSize / 16.f;
        ImGui_ImplDX11_NewFrame(); ImGui_ImplWin32_NewFrame();
        io.DisplayFramebufferScale={info.Width / float(rc.right), info.Height / float(rc.bottom)};
        ImGui::NewFrame();
        ACSFrame f{w,chain,++app->frames,info.Width,info.Height,GetForegroundWindow()==w,app->menu};
        app->draw(f);
        ImGui::Render();
        input->capture=app->menu || app->console;
        input->menuKey=app->cfg.menuKey; input->consoleKey=app->cfg.consoleKey;
        if (!ImGui::GetDrawData()->TotalVtxCount) return;
        ComPtr<ID3D11RenderTargetView> view;
        if (FAILED(device->CreateRenderTargetView(back.Get(),nullptr,&view))) return;
        // Isolate all graphics state and unbind every back-buffer reference before ResizeBuffers.
        ComPtr<ID3DDeviceContextState> prior;
        context->SwapDeviceContextState(state.Get(),&prior);
        struct Restore {
            ID3D11DeviceContext1* ctx;
            ID3DDeviceContextState* old;
            ~Restore() {ctx->ClearState(); ctx->SwapDeviceContextState(old,nullptr);}
        } restore{context.Get(),prior.Get()};
        context->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }
};
Renderer* renderer{};
HRESULT STDMETHODCALLTYPE present(IDXGISwapChain* chain,UINT sync,UINT flags) {
    if (!rendering && !broken && !(flags & DXGI_PRESENT_TEST)) {
        rendering=true;
        try { renderer->frame(chain); }
        catch (...) { broken=true; OutputDebugStringA("ACSFixes graphics stopped"); }
        rendering=false;
    }
    return original.load()(chain,sync,flags);
}
}
bool installGraphics() {
    // Obtain the runtime's actual x64 IDXGISwapChain vtable using a private, invisible probe.
    const auto wnd=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,8,8,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if (!wnd) return false;
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount=1; sd.BufferDesc.Width=sd.BufferDesc.Height=8;
    sd.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow=wnd;
    sd.SampleDesc.Count=1; sd.Windowed=TRUE;
    ComPtr<IDXGISwapChain> probe;
    ComPtr<ID3D11Device> dev;
    auto hr=D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,
        D3D11_SDK_VERSION,&sd,&probe,&dev,nullptr,nullptr);
    DestroyWindow(wnd);
    if (FAILED(hr) || !probe) return false;
    void** slot=&(*reinterpret_cast<void***>(probe.Get()))[8]; // IDXGISwapChain::Present
    void* previous=*slot;
    HMODULE owner{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(previous),&owner) || owner!=GetModuleHandleW(L"dxgi.dll")) {
        app->log("Present slot is owned by another module, left untouched"); return false;
    }
    input=new Input; renderer=new Renderer;
    input->menuKey=app->cfg.menuKey; input->consoleKey=app->cfg.consoleKey;
    original.store(reinterpret_cast<Present>(previous));
    DWORD old{};
    if (!VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&old)) return false;
    auto was=InterlockedCompareExchangePointer(slot,reinterpret_cast<void*>(present),previous);
    DWORD unused{};
    if (!VirtualProtect(slot,sizeof(void*),old,&unused)) app->log("DXGI page protection restore failed");
    if (was!=previous) return false;
    app->log("DX11 Present installed");
    return true;
}
