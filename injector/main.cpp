#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <winternl.h>
#include <TlHelp32.h>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

    using NtCreateThreadEx_t = NTSTATUS(NTAPI*)(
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

    using SetProcessValidCallTargets_t = BOOL(WINAPI*)(
        HANDLE hProcess,
        PVOID VirtualAddress,
        SIZE_T RegionSize,
        ULONG NumberOfOffsets,
        PCFG_CALL_TARGET_INFO OffsetInformation
        );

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

    std::vector<DWORD> FindAllProcessIdsByName(const std::wstring& processName) {
        std::vector<DWORD> pids;
        HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (hSnap == INVALID_HANDLE_VALUE) {
            return pids;
        }

        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);

        if (Process32FirstW(hSnap, &pe)) {
            do {
                if (_wcsicmp(pe.szExeFile, processName.c_str()) == 0) {
                    pids.push_back(pe.th32ProcessID);
                }
            } while (Process32NextW(hSnap, &pe));
        }

        CloseHandle(hSnap);
        return pids;
    }

    bool IsProcessRunning(const std::wstring& processName) {
        return !FindAllProcessIdsByName(processName).empty();
    }

    std::vector<DWORD> GetProcessThreads(DWORD pid) {
        std::vector<DWORD> threads;
        HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (hSnap == INVALID_HANDLE_VALUE) {
            return threads;
        }

        THREADENTRY32 te{};
        te.dwSize = sizeof(te);
        if (Thread32First(hSnap, &te)) {
            do {
                if (te.th32OwnerProcessID == pid) {
                    threads.push_back(te.th32ThreadID);
                }
            } while (Thread32Next(hSnap, &te));
        }

        CloseHandle(hSnap);
        return threads;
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

    void WhitelistCfgTarget(HANDLE hProcess, void* targetAddr) {
        HMODULE hKernelBase = GetModuleHandleW(L"kernelbase.dll");
        if (!hKernelBase) return;

        auto pSetProcessValidCallTargets = reinterpret_cast<SetProcessValidCallTargets_t>(
            GetProcAddress(hKernelBase, "SetProcessValidCallTargets")
            );
        if (!pSetProcessValidCallTargets) return;

        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQueryEx(hProcess, targetAddr, &mbi, sizeof(mbi)) == 0) return;

        CFG_CALL_TARGET_INFO targetInfo{};
        targetInfo.Offset = reinterpret_cast<ULONG_PTR>(targetAddr) - reinterpret_cast<ULONG_PTR>(mbi.AllocationBase);
        targetInfo.Flags = CFG_CALL_TARGET_VALID;

        pSetProcessValidCallTargets(hProcess, mbi.AllocationBase, mbi.RegionSize, 1, &targetInfo);
    }

    // Methode 1: NtCreateThreadEx (omzeilt Win32 CreateRemoteThread foutcode 87 op Windows 10/11)
    bool TryInjectNtCreateThreadEx(HANDLE hProcess, void* remotePathMem, LPTHREAD_START_ROUTINE pLoadLibraryW, std::wstring& outErr) {
        HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
        auto pNtCreateThreadEx = reinterpret_cast<NtCreateThreadEx_t>(
            hNtdll ? GetProcAddress(hNtdll, "NtCreateThreadEx") : nullptr
            );

        if (!pNtCreateThreadEx) {
            outErr = L"NtCreateThreadEx niet gevonden in ntdll.dll.";
            return false;
        }

        WhitelistCfgTarget(hProcess, reinterpret_cast<void*>(pLoadLibraryW));

        HANDLE hRemoteThread = nullptr;
        NTSTATUS status = pNtCreateThreadEx(
            &hRemoteThread,
            THREAD_ALL_ACCESS,
            nullptr,
            hProcess,
            reinterpret_cast<PVOID>(pLoadLibraryW),
            remotePathMem,
            0,
            0,
            0,
            0,
            nullptr
        );

        if (status < 0 || !hRemoteThread) {
            wchar_t hexBuf[32];
            swprintf_s(hexBuf, L"0x%08X", static_cast<unsigned int>(status));
            outErr = L"NtCreateThreadEx mislukt (NTSTATUS " + std::wstring(hexBuf) + L").";
            return false;
        }

        WaitForSingleObject(hRemoteThread, 10000);

        DWORD exitCode = 0;
        GetExitCodeThread(hRemoteThread, &exitCode);
        CloseHandle(hRemoteThread);

        if (exitCode == 0) {
            outErr = L"LoadLibraryW gaf 0 terug (controleer of DLL als Release|x64 is gebouwd).";
            return false;
        }

        return true;
    }

    // Methode 2: Thread Hijacking (maakt GEEN nieuwe thread aan - omzeilt foutcode 87 volledig)
    bool TryInjectThreadHijack(DWORD pid, HANDLE hProcess, const std::wstring& wideDllPath, LPTHREAD_START_ROUTINE pLoadLibraryW, std::wstring& outErr) {
        auto threads = GetProcessThreads(pid);
        if (threads.empty()) {
            outErr = L"Geen actieve threads gevonden in doelproces.";
            return false;
        }

        // Layout van remote buffer:
        // [0x000 .. 0x0FF] : x64 shellcode
        // [0x100 .. 0x3FF] : wchar_t dllPath
        // [0x400 .. 0x407] : uint64_t doneFlag (0 = bezig, 1 = klaar)
        constexpr SIZE_T kTotalSize = 0x1000;
        constexpr SIZE_T kPathOffset = 0x100;
        constexpr SIZE_T kFlagOffset = 0x400;

        BYTE* remoteBase = static_cast<BYTE*>(
            VirtualAllocEx(hProcess, nullptr, kTotalSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)
            );
        if (!remoteBase) {
            outErr = L"VirtualAllocEx (RWX) mislukt (foutcode " + std::to_wstring(GetLastError()) + L").";
            return false;
        }

        BYTE* remotePathAddr = remoteBase + kPathOffset;
        BYTE* remoteFlagAddr = remoteBase + kFlagOffset;

        size_t pathBytes = (wideDllPath.size() + 1) * sizeof(wchar_t);
        if (!WriteProcessMemory(hProcess, remotePathAddr, wideDllPath.c_str(), pathBytes, nullptr)) {
            outErr = L"WriteProcessMemory (pad) mislukt (foutcode " + std::to_wstring(GetLastError()) + L").";
            VirtualFreeEx(hProcess, remoteBase, 0, MEM_RELEASE);
            return false;
        }

        // Probeer de hoofdthread (of een van de eerste threads) te kapen
        for (DWORD tid : threads) {
            HANDLE hThread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, tid);
            if (!hThread) continue;

            if (SuspendThread(hThread) == static_cast<DWORD>(-1)) {
                CloseHandle(hThread);
                continue;
            }

            CONTEXT ctx{};
            ctx.ContextFlags = CONTEXT_FULL;
            if (!GetThreadContext(hThread, &ctx)) {
                ResumeThread(hThread);
                CloseHandle(hThread);
                continue;
            }

            uint64_t originalRip = ctx.Rip;
            uint64_t dllPathU64 = reinterpret_cast<uint64_t>(remotePathAddr);
            uint64_t loadLibU64 = reinterpret_cast<uint64_t>(pLoadLibraryW);
            uint64_t flagU64 = reinterpret_cast<uint64_t>(remoteFlagAddr);

            std::vector<uint8_t> sc;
            auto pushBytes = [&](std::initializer_list<uint8_t> b) { sc.insert(sc.end(), b); };
            auto pushU64 = [&](uint64_t v) {
                for (int i = 0; i < 8; ++i) sc.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
                };

            // Bewaar flags en volatile registers
            pushBytes({ 0x9C });                         // pushfq
            pushBytes({ 0x50 });                         // push rax
            pushBytes({ 0x51 });                         // push rcx
            pushBytes({ 0x52 });                         // push rdx
            pushBytes({ 0x41, 0x50 });                   // push r8
            pushBytes({ 0x41, 0x51 });                   // push r9
            pushBytes({ 0x41, 0x52 });                   // push r10
            pushBytes({ 0x41, 0x53 });                   // push r11

            // 16-byte stack alignment + 32-byte shadow space voor Windows x64 ABI
            pushBytes({ 0x48, 0x89, 0xE0 });             // mov rax, rsp
            pushBytes({ 0x48, 0x83, 0xE4, 0xF0 });       // and rsp, -16
            pushBytes({ 0x48, 0x83, 0xEC, 0x30 });       // sub rsp, 0x30
            pushBytes({ 0x48, 0x89, 0x44, 0x24, 0x20 }); // mov [rsp+0x20], rax

            // LoadLibraryW(remotePathAddr)
            pushBytes({ 0x48, 0xB9 }); pushU64(dllPathU64); // mov rcx, dllPath
            pushBytes({ 0x48, 0xB8 }); pushU64(loadLibU64); // mov rax, LoadLibraryW
            pushBytes({ 0xFF, 0xD0 });                      // call rax

            // Markeer doneFlag = 1
            pushBytes({ 0x48, 0xB9 }); pushU64(flagU64);    // mov rcx, remoteFlagAddr
            pushBytes({ 0xC6, 0x01, 0x01 });                // mov byte ptr [rcx], 1

            // Herstel stack, registers en spring terug naar originalRip
            pushBytes({ 0x48, 0x8B, 0x64, 0x24, 0x20 }); // mov rsp, [rsp+0x20]
            pushBytes({ 0x41, 0x5B });                   // pop r11
            pushBytes({ 0x41, 0x5A });                   // pop r10
            pushBytes({ 0x41, 0x59 });                   // pop r9
            pushBytes({ 0x41, 0x58 });                   // pop r8
            pushBytes({ 0x5A });                         // pop rdx
            pushBytes({ 0x59 });                         // pop rcx
            pushBytes({ 0x58 });                         // pop rax
            pushBytes({ 0x9D });                         // popfq
            pushBytes({ 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 }); // jmp qword ptr [rip+0]
            pushU64(originalRip);

            if (!WriteProcessMemory(hProcess, remoteBase, sc.data(), sc.size(), nullptr)) {
                ResumeThread(hThread);
                CloseHandle(hThread);
                continue;
            }

            ctx.Rip = reinterpret_cast<uint64_t>(remoteBase);
            if (!SetThreadContext(hThread, &ctx)) {
                ResumeThread(hThread);
                CloseHandle(hThread);
                continue;
            }

            ResumeThread(hThread);
            CloseHandle(hThread);

            // Wacht tot shellcode uitgevoerd is (max 4 sec)
            for (int attempt = 0; attempt < 80; ++attempt) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                uint8_t done = 0;
                if (ReadProcessMemory(hProcess, remoteFlagAddr, &done, sizeof(done), nullptr) && done == 1) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    VirtualFreeEx(hProcess, remoteBase, 0, MEM_RELEASE);
                    return true;
                }
            }

            // Als deze thread sliep (niet wakker werd), probeer de volgende thread
        }

        outErr = L"Thread Hijacking kon geen actieve thread uitvoeren.";
        return false;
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

        // Controleer of het proces nog echt leeft (geen zombie/afsluitend proces)
        DWORD exitCode = 0;
        if (GetExitCodeProcess(hProcess, &exitCode) && exitCode != STILL_ACTIVE) {
            CloseHandle(hProcess);
            outError = L"Doelproces (PID " + std::to_wstring(pid) + L") is al afgesloten.";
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

        // Stap 1: Probeer NtCreateThreadEx
        std::wstring ntErr;
        if (TryInjectNtCreateThreadEx(hProcess, remoteMem, pLoadLibraryW, ntErr)) {
            VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
            CloseHandle(hProcess);
            return true;
        }

        std::wcout << L"[!] " << ntErr << L"\n";
        std::wcout << L"[*] Overschakelen op Thread Hijacking (zonder nieuwe thread)...\n";

        VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);

        // Stap 2: Fallback naar Thread Hijacking
        std::wstring hijackErr;
        if (TryInjectThreadHijack(pid, hProcess, widePath, pLoadLibraryW, hijackErr)) {
            CloseHandle(hProcess);
            return true;
        }

        CloseHandle(hProcess);
        outError = ntErr + L"\n       " + hijackErr;
        return false;
    }

} // namespace

int wmain(int argc, wchar_t* argv[]) {
    SetConsoleTitleW(L"SiegeThrowback DLL Injector");

    std::wstring targetProcess = L"RainbowSix.exe";
    fs::path dllPath = GetExecutableDirectory() / L"SiegeThrowbackInternal.dll";

    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        fs::path candidate(arg);
        if (candidate.extension() == L".dll" || candidate.extension() == L".DLL") {
            dllPath = candidate;
        }
        else if (!arg.empty()) {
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
        system("pause");
        return 1;
    }

    std::wcout << L"[+] DLL gevonden : " << dllPath.wstring() << L"\n";
    std::wcout << L"[+] Doelproces   : " << targetProcess << L"\n";

    if (EnableDebugPrivilege()) {
        std::wcout << L"[+] SeDebugPrivilege ingeschakeld.\n";
    }
    else {
        std::wcout << L"[!] SeDebugPrivilege niet beschikbaar (start als Admin als OpenProcess faalt).\n";
    }

    if (IsProcessRunning(L"RainbowSix_BE.exe") || IsProcessRunning(L"BEService.exe")) {
        std::wcout << L"\n[WAARSCHUWING] BattlEye is actief! User-mode injectie wordt geblokkeerd\n";
        std::wcout << L"               zolang BattlEye draait. Start je Throwback-build zonder BE.\n";
    }

    std::wcout << L"\n[*] Wachten op " << targetProcess << L"...\n";

    DWORD pid = 0;
    while (true) {
        auto pids = FindAllProcessIdsByName(targetProcess);
        if (!pids.empty()) {
            // Kies het laatste (nieuwste) actieve proces met threads
            for (auto it = pids.rbegin(); it != pids.rend(); ++it) {
                if (!GetProcessThreads(*it).empty()) {
                    pid = *it;
                    break;
                }
            }
            if (pid != 0) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    std::wcout << L"[+] Proces gevonden! PID: " << pid << L"\n";

    if (IsModuleAlreadyLoaded(pid, dllPath.filename().wstring())) {
        std::wcout << L"[!] " << dllPath.filename().wstring() << L" is al geinjecteerd in dit proces.\n";
        std::wcout << L"    Druk in-game op INSERT om het menu te openen of END om te unloaden.\n\n";
        std::this_thread::sleep_for(std::chrono::seconds(3));
        return 0;
    }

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