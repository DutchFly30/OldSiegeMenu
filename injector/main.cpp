#include <Windows.h>
#include <TlHelp32.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#ifndef PROCESS_SET_LIMITED_INFORMATION
#define PROCESS_SET_LIMITED_INFORMATION 0x0200
#endif

using NTSTATUS = LONG;

using pNtCreateThreadEx = NTSTATUS(NTAPI*)(
    PHANDLE ThreadHandle,
    ACCESS_MASK DesiredAccess,
    PVOID ObjectAttributes,
    HANDLE ProcessHandle,
    PVOID StartRoutine,
    PVOID Argument,
    ULONG CreateFlags,
    SIZE_T ZeroBits,
    SIZE_T StackSize,
    SIZE_T MaximumStackSize,
    PVOID AttributeList
    );

static bool EnableDebugPrivilege() {
    HANDLE hToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
        return false;
    }
    TOKEN_PRIVILEGES tp{};
    if (!LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME, &tp.Privileges[0].Luid)) {
        CloseHandle(hToken);
        return false;
    }
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    BOOL ok = AdjustTokenPrivileges(hToken, FALSE, &tp, sizeof(tp), nullptr, nullptr);
    DWORD err = GetLastError();
    CloseHandle(hToken);
    return ok && (err == ERROR_SUCCESS);
}

static DWORD FindProcessIdByName(const std::wstring& exeName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);

    DWORD pid = 0;
    if (Process32FirstW(snap, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, exeName.c_str()) == 0) {
                pid = entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(snap, &entry));
    }
    CloseHandle(snap);
    return pid;
}

static bool IsModuleLoaded(DWORD pid, const std::wstring& dllName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return false;

    MODULEENTRY32W mod{};
    mod.dwSize = sizeof(mod);

    bool found = false;
    if (Module32FirstW(snap, &mod)) {
        do {
            if (_wcsicmp(mod.szModule, dllName.c_str()) == 0) {
                found = true;
                break;
            }
        } while (Module32NextW(snap, &mod));
    }
    CloseHandle(snap);
    return found;
}

static void WhitelistCfgTarget(HANDLE hProc, PVOID targetAddress) {
    using pSetProcessValidCallTargets = BOOL(WINAPI*)(HANDLE, PVOID, SIZE_T, ULONG, PVOID);
    HMODULE hKernelBase = GetModuleHandleW(L"kernelbase.dll");
    if (!hKernelBase) return;

    auto fnSetValidTargets = reinterpret_cast<pSetProcessValidCallTargets>(
        GetProcAddress(hKernelBase, "SetProcessValidCallTargets"));
    if (!fnSetValidTargets) return;

    struct CFG_CALL_TARGET_INFO_LOCAL {
        ULONG_PTR Offset;
        ULONG_PTR Flags;
    };

    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQueryEx(hProc, targetAddress, &mbi, sizeof(mbi)) == 0) return;

    CFG_CALL_TARGET_INFO_LOCAL info{};
    info.Offset = reinterpret_cast<ULONG_PTR>(targetAddress) - reinterpret_cast<ULONG_PTR>(mbi.AllocationBase);
    info.Flags = 0x00000001; // CFG_CALL_TARGET_VALID

    fnSetValidTargets(hProc, mbi.AllocationBase, mbi.RegionSize, 1, &info);
}

static DWORD FindMainWindowThreadId(DWORD pid) {
    struct EnumCtx {
        DWORD targetPid;
        DWORD bestTid;
    } ctx{ pid, 0 };

    EnumWindows([](HWND hwnd, LPARAM lParam) -> BOOL {
        auto* c = reinterpret_cast<EnumCtx*>(lParam);
        DWORD wPid = 0;
        DWORD wTid = GetWindowThreadProcessId(hwnd, &wPid);
        if (wPid == c->targetPid && IsWindowVisible(hwnd)) {
            c->bestTid = wTid;
            return FALSE;
        }
        return TRUE;
        }, reinterpret_cast<LPARAM>(&ctx));

    return ctx.bestTid;
}

static std::vector<DWORD> GetProcessThreads(DWORD pid) {
    std::vector<DWORD> tids;
    DWORD mainTid = FindMainWindowThreadId(pid);
    if (mainTid != 0) {
        tids.push_back(mainTid);
    }

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return tids;

    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    if (Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID == pid && te.th32ThreadID != mainTid) {
                tids.push_back(te.th32ThreadID);
            }
        } while (Thread32Next(snap, &te));
    }
    CloseHandle(snap);
    return tids;
}

static bool TryInjectNtCreateThreadEx(HANDLE hProc, PVOID pLoadLibraryW, PVOID remotePath, DWORD& outErr) {
    HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
    if (!hNtdll) { outErr = ERROR_MOD_NOT_FOUND; return false; }

    auto NtCreateThreadEx = reinterpret_cast<pNtCreateThreadEx>(
        GetProcAddress(hNtdll, "NtCreateThreadEx"));
    if (!NtCreateThreadEx) { outErr = ERROR_PROC_NOT_FOUND; return false; }

    HANDLE hThread = nullptr;
    NTSTATUS status = NtCreateThreadEx(
        &hThread,
        THREAD_ALL_ACCESS,
        nullptr,
        hProc,
        pLoadLibraryW,
        remotePath,
        0,
        0,
        0,
        0,
        nullptr
    );

    if (status < 0 || !hThread) {
        outErr = static_cast<DWORD>(status);
        return false;
    }

    WaitForSingleObject(hThread, 4000);
    CloseHandle(hThread);
    outErr = 0;
    return true;
}

static bool TryInjectCreateRemoteThread(HANDLE hProc, PVOID pLoadLibraryW, PVOID remotePath, DWORD& outErr) {
    HANDLE hThread = CreateRemoteThread(
        hProc,
        nullptr,
        0,
        reinterpret_cast<LPTHREAD_START_ROUTINE>(pLoadLibraryW),
        remotePath,
        0,
        nullptr
    );
    if (!hThread) {
        outErr = GetLastError();
        return false;
    }
    WaitForSingleObject(hThread, 4000);
    CloseHandle(hThread);
    outErr = 0;
    return true;
}

static bool TryInjectThreadHijack(HANDLE hProc, DWORD pid, PVOID pLoadLibraryW, PVOID remotePath, const std::wstring& dllName) {
    // 64-bit shellcode (72 bytes) die registers bewaart, LoadLibraryW(remotePath) aanroept en terugspringt naar originele RIP
    uint8_t shellcode[] = {
        0x50,                                                       // push rax
        0x51,                                                       // push rcx
        0x52,                                                       // push rdx
        0x41, 0x50,                                                 // push r8
        0x41, 0x51,                                                 // push r9
        0x41, 0x52,                                                 // push r10
        0x41, 0x53,                                                 // push r11
        0x48, 0x89, 0xE5,                                           // mov rbp, rsp
        0x48, 0x83, 0xE4, 0xF0,                                     // and rsp, -16
        0x48, 0x83, 0xEC, 0x20,                                     // sub rsp, 0x20
        0x48, 0xB9, 0,0,0,0,0,0,0,0,                                // mov rcx, remotePath   (+24)
        0x48, 0xB8, 0,0,0,0,0,0,0,0,                                // mov rax, LoadLibraryW (+34)
        0xFF, 0xD0,                                                 // call rax
        0x48, 0x89, 0xEC,                                           // mov rsp, rbp
        0x41, 0x5B,                                                 // pop r11
        0x41, 0x5A,                                                 // pop r10
        0x41, 0x59,                                                 // pop r9
        0x41, 0x58,                                                 // pop r8
        0x5A,                                                       // pop rdx
        0x59,                                                       // pop rcx
        0x58,                                                       // pop rax
        0xFF, 0x25, 0x00, 0x00, 0x00, 0x00,                         // jmp [rip+0]
        0,0,0,0,0,0,0,0                                             // original RIP          (+64)
    };

    uint64_t rPath = reinterpret_cast<uint64_t>(remotePath);
    uint64_t rLoad = reinterpret_cast<uint64_t>(pLoadLibraryW);
    std::memcpy(shellcode + 24, &rPath, sizeof(uint64_t));
    std::memcpy(shellcode + 34, &rLoad, sizeof(uint64_t));

    PVOID remoteStub = VirtualAllocEx(hProc, nullptr, sizeof(shellcode), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!remoteStub) return false;

    WhitelistCfgTarget(hProc, remoteStub);

    auto tids = GetProcessThreads(pid);
    // Beperk aantal pogingen tot de eerste 12 threads (inclusief de actieve hoofdthread op index 0)
    if (tids.size() > 12) tids.resize(12);

    for (DWORD tid : tids) {
        HANDLE hThread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, tid);
        if (!hThread) continue;

        if (SuspendThread(hThread) == static_cast<DWORD>(-1)) {
            CloseHandle(hThread);
            continue;
        }

        CONTEXT ctx{};
        ctx.ContextFlags = CONTEXT_CONTROL;
        if (!GetThreadContext(hThread, &ctx)) {
            ResumeThread(hThread);
            CloseHandle(hThread);
            continue;
        }

        uint64_t origRip = ctx.Rip;
        std::memcpy(shellcode + 64, &origRip, sizeof(uint64_t));

        SIZE_T written = 0;
        if (!WriteProcessMemory(hProc, remoteStub, shellcode, sizeof(shellcode), &written)) {
            ResumeThread(hThread);
            CloseHandle(hThread);
            continue;
        }

        ctx.Rip = reinterpret_cast<DWORD64>(remoteStub);
        if (!SetThreadContext(hThread, &ctx)) {
            ResumeThread(hThread);
            CloseHandle(hThread);
            continue;
        }

        ResumeThread(hThread);
        CloseHandle(hThread);

        // Korte poll (max 150ms per thread i.p.v. 4000ms) zodat slapende threads geen vertraging geven
        for (int i = 0; i < 6; ++i) {
            Sleep(25);
            if (IsModuleLoaded(pid, dllName)) {
                return true;
            }
        }
    }

    return IsModuleLoaded(pid, dllName);
}

int wmain(int argc, wchar_t* argv[]) {
    std::wcout << L"=== Siege Throwback Internal Injector ===\n";

    if (EnableDebugPrivilege()) {
        std::wcout << L"[+] SeDebugPrivilege ingeschakeld.\n";
    }

    std::filesystem::path exeDir = std::filesystem::path(argv[0]).parent_path();
    std::filesystem::path dllPath = (argc > 1)
        ? std::filesystem::path(argv[1])
        : (exeDir / L"SiegeThrowbackInternal.dll");

    std::error_code ec;
    dllPath = std::filesystem::weakly_canonical(dllPath, ec);
    if (!std::filesystem::exists(dllPath, ec)) {
        std::wcerr << L"[-] DLL niet gevonden: " << dllPath << L"\n";
        std::wcout << L"Druk op Enter om te sluiten...\n";
        std::cin.get();
        return 1;
    }

    const std::wstring targetExe = L"RainbowSix.exe";
    std::wcout << L"[*] Zoeken naar " << targetExe << L"...\n";

    DWORD pid = FindProcessIdByName(targetExe);
    if (pid == 0) {
        std::wcerr << L"[-] RainbowSix.exe draait niet. Start eerst de game.\n";
        std::wcout << L"Druk op Enter om te sluiten...\n";
        std::cin.get();
        return 1;
    }

    std::wcout << L"[+] Proces gevonden (PID: " << pid << L")\n";

    DWORD desiredAccess = PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ |
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_SET_LIMITED_INFORMATION;
    HANDLE hProc = OpenProcess(desiredAccess, FALSE, pid);
    if (!hProc) {
        hProc = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ |
            PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION, FALSE, pid);
    }
    if (!hProc) {
        std::wcerr << L"[-] OpenProcess mislukt (foutcode: " << GetLastError()
            << L"). Start de injector als Administrator!\n";
        std::wcout << L"Druk op Enter om te sluiten...\n";
        std::cin.get();
        return 1;
    }

    std::wstring fullDllStr = dllPath.wstring();
    std::wstring dllFileName = dllPath.filename().wstring();
    SIZE_T allocSize = (fullDllStr.size() + 1) * sizeof(wchar_t);

    PVOID remoteMem = VirtualAllocEx(hProc, nullptr, allocSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remoteMem) {
        std::wcerr << L"[-] VirtualAllocEx mislukt (foutcode: " << GetLastError() << L").\n";
        CloseHandle(hProc);
        std::cin.get();
        return 1;
    }

    if (!WriteProcessMemory(hProc, remoteMem, fullDllStr.c_str(), allocSize, nullptr)) {
        std::wcerr << L"[-] WriteProcessMemory mislukt (foutcode: " << GetLastError() << L").\n";
        VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProc);
        std::cin.get();
        return 1;
    }

    HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
    PVOID pLoadLibraryW = reinterpret_cast<PVOID>(GetProcAddress(hKernel32, "LoadLibraryW"));
    WhitelistCfgTarget(hProc, pLoadLibraryW);

    bool injected = false;
    DWORD ntErr = 0;

    std::wcout << L"[*] Poging 1: NtCreateThreadEx...\n";
    if (TryInjectNtCreateThreadEx(hProc, pLoadLibraryW, remoteMem, ntErr) && IsModuleLoaded(pid, dllFileName)) {
        injected = true;
    }

    if (!injected) {
        std::wcout << L"[!] NtCreateThreadEx (0x" << std::hex << ntErr << std::dec << L") geblokkeerd. Poging 2: CreateRemoteThread...\n";
        DWORD crtErr = 0;
        if (TryInjectCreateRemoteThread(hProc, pLoadLibraryW, remoteMem, crtErr) && IsModuleLoaded(pid, dllFileName)) {
            injected = true;
        }
    }

    if (!injected) {
        std::wcout << L"[!] Poging 3: Snelle Thread Hijack op actieve game-thread...\n";
        injected = TryInjectThreadHijack(hProc, pid, pLoadLibraryW, remoteMem, dllFileName);
    }

    CloseHandle(hProc);

    if (!injected) {
        std::wcerr << L"[-] Injectie mislukt. Controleer of BattlEye uitstaat op je throwback build.\n";
        std::wcout << L"Druk op Enter om te sluiten...\n";
        std::cin.get();
        return 1;
    }

    std::wcout << L"[+] Succesvol geinjecteerd in RainbowSix.exe!\n";
    std::wcout << L"[+] Druk op INSERT in-game om het menu te openen/sluiten, en END om te unloaden.\n";
    Sleep(1200);
    return 0;
}