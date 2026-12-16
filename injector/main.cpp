#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <TlHelp32.h>
#include <chrono>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>

namespace fs = std::filesystem;

namespace {

bool EnableDebugPrivilege() {
    HANDLE hToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
        return false;
    }

    TOKEN_PRIVILEGES tp{};
    LUID luid{};
    if (!LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME, &luid)) {
        CloseHandle(hToken);
        return false;
    }

    tp.PrivilegeCount = 1;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    BOOL ok = AdjustTokenPrivileges(hToken, FALSE, &tp, sizeof(tp), nullptr, nullptr);
    DWORD err = GetLastError();
    CloseHandle(hToken);
    return ok && (err == ERROR_SUCCESS);
}

DWORD FindProcessIdByName(const std::wstring& processName) {
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        return 0;
    }

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);

    DWORD foundPid = 0;
    if (Process32FirstW(hSnap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, processName.c_str()) == 0) {
                foundPid = pe.th32ProcessID;
                break;
            }
        } while (Process32NextW(hSnap, &pe));
    }

    CloseHandle(hSnap);
    return foundPid;
}

bool IsModuleAlreadyLoaded(DWORD pid, const std::wstring& dllFileName) {
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (hSnap == INVALID_HANDLE_VALUE) {
        return false;
    }

    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);

    bool loaded = false;
    if (Module32FirstW(hSnap, &me)) {
        do {
            if (_wcsicmp(me.szModule, dllFileName.c_str()) == 0) {
                loaded = true;
                break;
            }
        } while (Module32NextW(hSnap, &me));
    }

    CloseHandle(hSnap);
    return loaded;
}

fs::path GetExecutableDirectory() {
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return fs::current_path();
    }
    return fs::path(buf).parent_path();
}

bool InjectDll(DWORD pid, const fs::path& dllPath, std::wstring& outError) {
    HANDLE hProcess = OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
        FALSE,
        pid
    );

    if (!hProcess) {
        outError = L"OpenProcess mislukt (foutcode " + std::to_wstring(GetLastError()) +
                   L"). Start SiegeThrowbackInjector.exe als Administrator.";
        return false;
    }

    BOOL isWow64 = FALSE;
    if (IsWow64Process(hProcess, &isWow64) && isWow64) {
        CloseHandle(hProcess);
        outError = L"Doelproces is 32-bit (x86), maar SiegeThrowbackInternal.dll is 64-bit (x64).";
        return false;
    }

    std::wstring widePath = dllPath.wstring();
    size_t bytesToAlloc = (widePath.size() + 1) * sizeof(wchar_t);

    void* remoteMem = VirtualAllocEx(hProcess, nullptr, bytesToAlloc, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remoteMem) {
        outError = L"VirtualAllocEx mislukt (foutcode " + std::to_wstring(GetLastError()) + L").";
        CloseHandle(hProcess);
        return false;
    }

    if (!WriteProcessMemory(hProcess, remoteMem, widePath.c_str(), bytesToAlloc, nullptr)) {
        outError = L"WriteProcessMemory mislukt (foutcode " + std::to_wstring(GetLastError()) + L").";
        VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProcess);
        return false;
    }

    HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
    auto pLoadLibraryW = reinterpret_cast<LPTHREAD_START_ROUTINE>(
        hKernel32 ? GetProcAddress(hKernel32, "LoadLibraryW") : nullptr
    );

    if (!pLoadLibraryW) {
        outError = L"Kon LoadLibraryW niet vinden in kernel32.dll.";
        VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProcess);
        return false;
    }

    HANDLE hRemoteThread = CreateRemoteThread(hProcess, nullptr, 0, pLoadLibraryW, remoteMem, 0, nullptr);
    if (!hRemoteThread) {
        outError = L"CreateRemoteThread mislukt (foutcode " + std::to_wstring(GetLastError()) + L").";
        VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProcess);
        return false;
    }

    WaitForSingleObject(hRemoteThread, 10000);

    DWORD remoteModuleLow = 0;
    GetExitCodeThread(hRemoteThread, &remoteModuleLow);

    CloseHandle(hRemoteThread);
    VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
    CloseHandle(hProcess);

    if (remoteModuleLow == 0) {
        outError = L"LoadLibraryW gaf 0 terug in het gameproces. Controleer of alle dependencies aanwezig zijn.";
        return false;
    }

    return true;
}

} // namespace

int wmain(int argc, wchar_t* argv[]) {
    SetConsoleTitleW(L"SiegeThrowback DLL Injector");

    std::wstring targetProcess = L"RainbowSix.exe";
    fs::path dllPath = GetExecutableDirectory() / L"SiegeThrowbackInternal.dll";

    // Ondersteun optionele argumenten:
    // 1) Drag & drop van een .dll bestand op de .exe
    // 2) Eigen procesnaam, bijv.: SiegeThrowbackInjector.exe RainbowSix_Vulkan.exe
    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        fs::path candidate(arg);
        if (candidate.extension() == L".dll" || candidate.extension() == L".DLL") {
            dllPath = candidate;
        } else if (!arg.empty()) {
            targetProcess = arg;
            if (targetProcess.find(L'.') == std::wstring::npos) {
                targetProcess += L".exe";
            }
        }
    }

    std::wcout << L"====================================================\n";
    std::wcout << L"  SIEGE THROWBACK INTERNAL // DLL INJECTOR (x64)\n";
    std::wcout << L"====================================================\n\n";

    std::error_code ec;
    dllPath = fs::weakly_canonical(dllPath, ec);

    if (!fs::exists(dllPath, ec)) {
        std::wcerr << L"[FOUT] DLL niet gevonden op pad:\n       " << dllPath.wstring() << L"\n\n";
        std::wcerr << L"Zorg dat SiegeThrowbackInternal.dll in dezelfde map staat als deze injector\n";
        std::wcerr << L"of sleep de .dll direct op SiegeThrowbackInjector.exe.\n\n";
        system("pause");
        return 1;
    }

    std::wcout << L"[+] DLL gevonden : " << dllPath.wstring() << L"\n";
    std::wcout << L"[+] Doelproces   : " << targetProcess << L"\n";

    if (EnableDebugPrivilege()) {
        std::wcout << L"[+] SeDebugPrivilege ingeschakeld.\n";
    } else {
        std::wcout << L"[!] SeDebugPrivilege niet beschikbaar (start als Admin als OpenProcess faalt).\n";
    }

    std::wcout << L"\n[*] Wachten op " << targetProcess << L"...\n";

    DWORD pid = 0;
    while ((pid = FindProcessIdByName(targetProcess)) == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    std::wcout << L"[+] Proces gevonden! PID: " << pid << L"\n";

    if (IsModuleAlreadyLoaded(pid, dllPath.filename().wstring())) {
        std::wcout << L"[!] " << dllPath.filename().wstring() << L" is al geinjecteerd in dit proces.\n";
        std::wcout << L"    Druk in-game op INSERT om het menu te openen of END om te unloaden.\n\n";
        std::this_thread::sleep_for(std::chrono::seconds(3));
        return 0;
    }

    // Korte pauze zodat een net gestart gamevenster eerst zijn DX11 swapchain kan aanmaken
    std::wcout << L"[*] Injecteren...\n";
    std::wstring errorMsg;
    if (!InjectDll(pid, dllPath, errorMsg)) {
        std::wcerr << L"\n[FOUT] Injectie mislukt:\n       " << errorMsg << L"\n\n";
        system("pause");
        return 1;
    }

    std::wcout << L"\n[SUCCES] DLL succesvol geinjecteerd in " << targetProcess << L" (PID " << pid << L")!\n";
    std::wcout << L"         - INSERT : Menu openen / sluiten\n";
    std::wcout << L"         - END    : DLL veilig unloaden\n\n";

    std::this_thread::sleep_for(std::chrono::seconds(3));
    return 0;
}
