#include <Windows.h>
#include "hooks/dx11_hook.h"
#include "features/internal_features.h"

namespace {
    HMODULE g_hModule = nullptr;

    DWORD WINAPI MainThread(LPVOID) {
        // Verifieer offsets op achtergrondthread zodat de DX11 render-thread nooit bevriest
        InternalFeatures::Initialize();

        if (!DX11Hook::Initialize()) {
            FreeLibraryAndExitThread(g_hModule, 1);
            return 1;
        }

        // Wacht tot END wordt ingedrukt om netjes te unloaden
        while (!(GetAsyncKeyState(VK_END) & 1)) {
            Sleep(100);
        }

        DX11Hook::Shutdown();
        Sleep(100);
        FreeLibraryAndExitThread(g_hModule, 0);
        return 0;
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hModule = hModule;
        DisableThreadLibraryCalls(hModule);
        HANDLE hThread = CreateThread(nullptr, 0, MainThread, nullptr, 0, nullptr);
        if (hThread) CloseHandle(hThread);
    }
    return TRUE;
}
