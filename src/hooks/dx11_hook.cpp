#include "dx11_hook.h"
#include "../ui/theme.h"
#include "../ui/menu.h"
#include "../core/settings.h"
#include "../features/esp_renderer.h"
#include "../features/internal_features.h"

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "MinHook.h"

#include <d3d11.h>
#include <dxgi.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace DX11Hook {

namespace {
    using PresentFn = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT);
    using ResizeBuffersFn = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

    PresentFn oPresent = nullptr;
    ResizeBuffersFn oResizeBuffers = nullptr;
    WNDPROC oWndProc = nullptr;

    ID3D11Device* g_Device = nullptr;
    ID3D11DeviceContext* g_Context = nullptr;
    ID3D11RenderTargetView* g_MainRTV = nullptr;
    HWND g_Hwnd = nullptr;
    bool g_Initialized = false;

    void CreateRenderTarget(IDXGISwapChain* pSwapChain) {
        ID3D11Texture2D* pBackBuffer = nullptr;
        if (SUCCEEDED(pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&pBackBuffer))) && pBackBuffer) {
            g_Device->CreateRenderTargetView(pBackBuffer, nullptr, &g_MainRTV);
            pBackBuffer->Release();
        }
    }

    void CleanupRenderTarget() {
        if (g_MainRTV) {
            g_Context->OMSetRenderTargets(1, &g_MainRTV, nullptr);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        }
    }

    // src/hooks/dx11_hook.cpp — aanpassing in hkWndProc
    LRESULT __stdcall hkWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
        if (uMsg == WM_KEYDOWN && wParam == static_cast<WPARAM>(g_Settings.misc.menuHotkey.vkCode)) {
            MenuUI::g_IsOpen = !MenuUI::g_IsOpen;
            return 0;
        }

        if (MenuUI::g_IsOpen) {
            ImGui_ImplWin32_WndProcHandler(hWnd, uMsg, wParam, lParam);
            // Blokkeer muis- en toetsenbord-events richting de game zodat je niet per ongeluk schiet of klikt in-game
            switch (uMsg) {
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
            case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
            case WM_MBUTTONDOWN: case WM_MBUTTONUP:
            case WM_MOUSEWHEEL:  case WM_MOUSEMOVE:
            case WM_KEYDOWN:     case WM_KEYUP:     case WM_CHAR:
            case WM_SYSKEYDOWN:  case WM_SYSKEYUP:
                return 0;
            }
        }

        return CallWindowProcW(oWndProc, hWnd, uMsg, wParam, lParam);
    }

    HRESULT __stdcall hkResizeBuffers(IDXGISwapChain* pSwapChain, UINT BufferCount, UINT Width, UINT Height, DXGI_FORMAT NewFormat, UINT SwapChainFlags) {
        CleanupRenderTarget();
        HRESULT hr = oResizeBuffers(pSwapChain, BufferCount, Width, Height, NewFormat, SwapChainFlags);
        if (SUCCEEDED(hr) && g_Device) {
            CreateRenderTarget(pSwapChain);
        }
        return hr;
    }

    HRESULT __stdcall hkPresent(IDXGISwapChain* pSwapChain, UINT SyncInterval, UINT Flags) {
        if (!g_Initialized) {
            if (SUCCEEDED(pSwapChain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&g_Device)))) {
                g_Device->GetImmediateContext(&g_Context);
                DXGI_SWAP_CHAIN_DESC sd{};
                pSwapChain->GetDesc(&sd);
                g_Hwnd = sd.OutputWindow;

                CreateRenderTarget(pSwapChain);
                oWndProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_Hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hkWndProc)));

                ImGui::CreateContext();
                ImGuiIO& io = ImGui::GetIO();
                io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
                io.IniFilename = nullptr;

                UITheme::ApplyDarkRedStyle();
                ImGui_ImplWin32_Init(g_Hwnd);
                ImGui_ImplDX11_Init(g_Device, g_Context);
                InternalFeatures::Initialize();
                g_Initialized = true;
            } else {
                return oPresent(pSwapChain, SyncInterval, Flags);
            }
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        ImGuiIO& io = ImGui::GetIO();
        io.MouseDrawCursor = MenuUI::g_IsOpen;

        InternalFeatures::Tick(io.DisplaySize.x, io.DisplaySize.y);
        EspRenderer::RenderBackgroundVisuals(io.DisplaySize.x, io.DisplaySize.y);
        MenuUI::Render();

        ImGui::Render();
        g_Context->OMSetRenderTargets(1, &g_MainRTV, nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        return oPresent(pSwapChain, SyncInterval, Flags);
    }
}

bool Initialize() {
    WNDCLASSEXW wc{ sizeof(WNDCLASSEXW), CS_CLASSDC, DefWindowProcW, 0, 0, GetModuleHandleW(nullptr), nullptr, nullptr, nullptr, nullptr, L"STDummyDX11", nullptr };
    RegisterClassExW(&wc);
    HWND dummyHwnd = CreateWindowW(wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = dummyHwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    IDXGISwapChain* pSwapChain = nullptr;
    ID3D11Device* pDevice = nullptr;
    ID3D11DeviceContext* pContext = nullptr;
    D3D_FEATURE_LEVEL featureLevel{};

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
        D3D11_SDK_VERSION, &sd, &pSwapChain, &pDevice, &featureLevel, &pContext);

    if (FAILED(hr)) {
        DestroyWindow(dummyHwnd);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    void** vtable = *reinterpret_cast<void***>(pSwapChain);
    void* targetPresent = vtable[8];
    void* targetResize  = vtable[13];

    pSwapChain->Release();
    pDevice->Release();
    pContext->Release();
    DestroyWindow(dummyHwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);

    if (MH_Initialize() != MH_OK) return false;
    if (MH_CreateHook(targetPresent, reinterpret_cast<void*>(&hkPresent), reinterpret_cast<void**>(&oPresent)) != MH_OK) return false;
    if (MH_CreateHook(targetResize, reinterpret_cast<void*>(&hkResizeBuffers), reinterpret_cast<void**>(&oResizeBuffers)) != MH_OK) return false;
    if (MH_EnableHook(MH_ALL_HOOKS) != MH_OK) return false;

    return true;
}

void Shutdown() {
    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();

    if (oWndProc && g_Hwnd) {
        SetWindowLongPtrW(g_Hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(oWndProc));
        oWndProc = nullptr;
    }

    if (g_Initialized) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        g_Initialized = false;
    }

    CleanupRenderTarget();
    if (g_Context) { g_Context->Release(); g_Context = nullptr; }
    if (g_Device)  { g_Device->Release();  g_Device = nullptr; }
}

} // namespace DX11Hook
