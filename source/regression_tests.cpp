#define SEEDPLUS_TEST
// Exercises production code against a disposable child process, never AsfPc.exe.
#include "main.cpp"
#include <cstdio>
#include <cstdlib>

void Check(bool condition, const char* message) {
    if (!condition) { fprintf(stderr, "FAIL: %s (Win32 %lu)\n", message, GetLastError()); exit(1); }
}

const BYTE fixtureFloor[] = {0x75, 0x05, 0xB8, 0xD2, 0x04, 0x00, 0x00};
constexpr DWORD kMtPatchAddress = 0x004C7844; // Read-only in production; check former patch site.
const BYTE fixtureMt[] = {0x85, 0xC9, 0x75, 0x05, 0xB9, 0x66, 0x19, 0x00, 0x00};

int RunFixture() {
    Check(VirtualAlloc((void*)0x00440000, 0x3000, MEM_COMMIT, PAGE_EXECUTE_READWRITE) != NULL, "fixture floor allocation");
    Check(VirtualAlloc((void*)0x004C0000, 0x9000, MEM_COMMIT, PAGE_EXECUTE_READWRITE) != NULL, "fixture MT allocation");
    Check(VirtualAlloc((void*)0x004D0000, 0xE000, MEM_COMMIT, PAGE_EXECUTE_READWRITE) != NULL, "fixture script allocation");
    // Cdecl adapter to the game's exact script WORD-write instruction and epilogue.
    BYTE writer[]={0x56,0x8B,0x74,0x24,0x08,0x8B,0x54,0x24,0x0C,0x8B,0x44,0x24,0x10,0xE9,0,0,0,0};
    DWORD writerJump=kDungeonWriteHookAddress-(0x004DD700+sizeof(writer));
    memcpy(writer+14,&writerJump,4);
    memcpy((void*)0x004DD700,writer,sizeof(writer));
    memcpy((void*)kDungeonWriteHookAddress,kExpectedDungeonWrite,sizeof(kExpectedDungeonWrite));
    *(WORD*)(kDungeonWriteHookAddress+8)=0xC35E; // pop esi; ret
    const BYTE prefix[] = {0x8B, 0x44, 0x24, 0x04, 0x85, 0xC0}; // mov eax,[esp+4]; test eax,eax
    memcpy((void*)0x00441E90, prefix, sizeof(prefix));
    memcpy((void*)kFloorHookAddress, fixtureFloor, sizeof(fixtureFloor));
    *(BYTE*)(kFloorHookAddress + 7) = 0xC3; // ret
    memcpy((void*)kMtPatchAddress, fixtureMt, sizeof(fixtureMt));
    *(DWORD*)0x00B3D4C4 = 0x20000000;
    BYTE* module = (BYTE*)0x20070000;
    *(DWORD*)(0x20000000 + 0x6aa00 + 85*4) = (DWORD)module;
    BYTE* base = module + 16;
    *(WORD*)(base + (0x5c3&63)*2) = 0x80;
    *(WORD*)(base + 0x80) = 0x5c3;
    *(DWORD*)(base + 0x82) = 0x100;
    const BYTE turnsCode[] = {0x1e,0xc8,7,0x1f,0xc8,7,0xb8,0,0,0x20,0xc8,7,0xb8,0,0};
    memcpy(base + 0x100, turnsCode, sizeof(turnsCode));
    {
        constexpr DWORD root = 0x20000000;
        *(BYTE*)(root + 0x28054) = 2;
        *(BYTE*)(root + 0x28054 + 0x154) = 1;
        *(WORD*)(root + 0x28054 + 0x15F6) = 27842;
        *(BYTE*)(root + 0x28054 + 0x15F5) = 0xA5;
        *(BYTE*)(root + 0x28054 + 0x15F8) = 0x5A;
    }
    FlushInstructionCache(GetCurrentProcess(), NULL, 0);
    DWORD value = 1, count = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), &value, sizeof(value), &count, NULL);
    while (ReadFile(GetStdHandle(STD_INPUT_HANDLE), &value, sizeof(value), &count, NULL) && count == sizeof(value)) {
        if (value == DWORD(-1)) break;
        if ((value & 0xFF000000)==0xEE000000) {
            typedef DWORD (__cdecl *ScriptWrite)(DWORD,DWORD,DWORD);
            DWORD entity=*(DWORD*)0x00B3D4C4+0x28054+0x1400;
            DWORD written=value & 0xFFFF;
            value=((ScriptWrite)0x004DD700)(entity,0,written);
            Check(value==written,"script write preserves EAX");
            WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), &value, sizeof(value), &count, NULL);
            continue;
        }
        typedef DWORD (__cdecl *SeedFunction)(DWORD);
        value = ((SeedFunction)0x00441E90)(value);
        WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), &value, sizeof(value), &count, NULL);
    }
    return 0;
}

struct Fixture {
    PROCESS_INFORMATION process = {};
    HANDLE input = NULL, output = NULL;
    Fixture() {
        SECURITY_ATTRIBUTES attributes = {sizeof(attributes), NULL, TRUE};
        HANDLE childInput, childOutput;
        Check(CreatePipe(&childInput, &input, &attributes, 0), "input pipe");
        Check(CreatePipe(&output, &childOutput, &attributes, 0), "output pipe");
        SetHandleInformation(input, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(output, HANDLE_FLAG_INHERIT, 0);
        char executable[MAX_PATH]; GetModuleFileNameA(NULL, executable, MAX_PATH);
        std::string command = std::string("\"") + executable + "\" --fixture";
        STARTUPINFOA start = {sizeof(start)};
        start.dwFlags = STARTF_USESTDHANDLES;
        start.hStdInput = childInput; start.hStdOutput = childOutput;
        start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        Check(CreateProcessA(NULL, &command[0], NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, NULL, &start, &process), "fixture process");
        Check(VirtualAllocEx(process.hProcess, (void*)0x00440000, 0x3000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE) != NULL, "reserve fixture floor");
        Check(VirtualAllocEx(process.hProcess, (void*)0x004C0000, 0x9000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE) != NULL, "reserve fixture MT");
        Check(VirtualAllocEx(process.hProcess, (void*)0x004D0000, 0xE000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE) != NULL, "reserve fixture script");
        Check(VirtualAllocEx(process.hProcess, (void*)0x00B30000, 0xE000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) != NULL, "reserve game root");
        Check(VirtualAllocEx(process.hProcess, (void*)0x20000000, 0x80000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) != NULL, "reserve game data");
        ResumeThread(process.hThread);
        CloseHandle(childInput); CloseHandle(childOutput);
        DWORD ready = 0, count = 0;
        Check(ReadFile(output, &ready, sizeof(ready), &count, NULL) && ready == 1, "fixture ready");
    }
    DWORD Invoke(DWORD value) {
        DWORD count = 0;
        Check(WriteFile(input, &value, sizeof(value), &count, NULL), "invoke write");
        Check(ReadFile(output, &value, sizeof(value), &count, NULL) && count == sizeof(value), "invoke read");
        return value;
    }
    WORD ReadDisplayedSeed() {
        DWORD root = 0; WORD value = 0; BYTE before = 0, after = 0;
        Check(ReadProcessMemory(process.hProcess, (void*)0x00B3D4C4, &root, 4, NULL), "AsukaTools root read");
        Check(ReadProcessMemory(process.hProcess, (void*)(root + 0x28054 + 0x15F6), &value, 2, NULL), "AsukaTools seed read");
        Check(ReadProcessMemory(process.hProcess, (void*)(root + 0x28054 + 0x15F5), &before, 1, NULL), "read neighbor before");
        Check(ReadProcessMemory(process.hProcess, (void*)(root + 0x28054 + 0x15F8), &after, 1, NULL), "read neighbor after");
        Check(before == 0xA5 && after == 0x5A, "seed writes are exactly two bytes");
        return value;
    }
    void WaitDisplayedSeed(WORD value) {
        for (int attempt = 0; attempt < 1000; ++attempt) {
            if (ReadDisplayedSeed() == value) return;
            Sleep(1);
        }
        Check(false, "AsukaTools display matches applied seed");
    }
    void VerifyRestored(DWORD allocation) {
        BYTE script[8];
        Check(ReadProcessMemory(process.hProcess,(void*)kDungeonWriteHookAddress,script,sizeof(script),NULL),"read restored script");
        Check(memcmp(script,kExpectedDungeonWrite,sizeof(script))==0,"exact script write restoration");
        BYTE floor[7], mt[9]; SIZE_T count = 0;
        Check(ReadProcessMemory(process.hProcess, (void*)kFloorHookAddress, floor, sizeof(floor), &count), "read restored floor");
        Check(ReadProcessMemory(process.hProcess, (void*)kMtPatchAddress, mt, sizeof(mt), &count), "read restored MT");
        Check(memcmp(floor, fixtureFloor, sizeof(floor)) == 0, "exact floor restoration");
        Check(memcmp(mt, fixtureMt, sizeof(mt)) == 0, "exact MT restoration");
        MEMORY_BASIC_INFORMATION info = {};
        Check(VirtualQueryEx(process.hProcess, (void*)allocation, &info, sizeof(info)) && info.State == MEM_FREE, "remote memory released");
        Check(g_hForceThread == NULL && !g_DirectHooksRunning && !g_hGameProcess, "local resources released");
        Check(Invoke(42) == 42 && Invoke(0) == 1234, "original behavior restored");
    }
    ~Fixture() {
        DWORD stop = DWORD(-1), count;
        if (input) WriteFile(input, &stop, sizeof(stop), &count, NULL);
        WaitForSingleObject(process.hProcess, 5000);
        if (input) CloseHandle(input);
        CloseHandle(output);
        CloseHandle(process.hThread); CloseHandle(process.hProcess);
    }
};


void CheckCompleteSeedPool() {
    Check(g_SeedPool.size() == 32768, "all 32768 candidates available");
    for (int seed = 0; seed <= 32767; ++seed)
        Check(g_SeedPool[seed] == seed, "complete candidate range without exclusions");
}

// Control the test RNG, without adding a production seed-selection interface.
void SetNextUnfixedDraw(int seed) {
    for (unsigned int state = 0; state < 1000000; ++state) {
        std::mt19937 engine(state);
        std::uniform_int_distribution<size_t> pick(0, 32767);
        if (pick(engine) == static_cast<size_t>(seed)) {
            g_RandomEngine.seed(state);
            return;
        }
    }
    Check(false, "find RNG state for unfixed boundary test");
}

void SetNextDungeonDraw(DWORD seed) {
    for (DWORD state = 1; state < 1000000; ++state) {
        DWORD next = state;
        next ^= next << 13; next ^= next >> 17; next ^= next << 5;
        if (next - 1 < MAXDWORD - (MAXDWORD % 32768) && (next - 1) % 32768 == seed) {
            Check(WriteRemote(g_RemoteSharedMem + 20, &state, sizeof(state)), "set fixture RNG state");
            return;
        }
    }
    Check(false, "find RNG state for dungeon boundary test");
}

int main(int argc, char**) {
    if (argc > 1) return RunFixture();
    EnsureSeedState();
    Check(g_SeedState->mode == 2 && !g_IsSeedActive && !g_hGameProcess, "startup does not patch or choose mode");
    BuildSeedPool(g_SeedPool);
    CheckCompleteSeedPool();
    Fixture fixture;
    Check(g_GameMenu.TrackProcess(fixture.process.dwProcessId), "all tests target disposable fixture");
    auto checkTurns = [&](bool enabled) {
        WORD operand = 0xffff; SIZE_T read = 0;
        Check(ReadProcessMemory(fixture.process.hProcess, (void*)0x20070111, &operand, 2, &read) && read == 2,
              "read remaining turns operand");
        Check(g_RemainingTurns.Enabled() == enabled && operand == (enabled ? 0 : 0x07c8),
              "remaining turns state and patch preserved independently");
    };
    Check(g_RemainingTurns.Enable(fixture.process.dwProcessId), "enable turns before RNG selection");
    SetNextUnfixedDraw(0);
    Check(StartSeedMode(1), "select unfixed mode");
    checkTurns(true);
    CheckCompleteSeedPool();
    Check(fixture.Invoke(42)==0, "unfixed can draw zero"); fixture.WaitDisplayedSeed(0);
    // Stop background draws before resetting the deterministic test RNG.
    StopForceThread();
    SetNextUnfixedDraw(32767);
    Check(StartSeedMode(1), "reselect unfixed mode");
    CheckCompleteSeedPool();
    Check(fixture.Invoke(42)==32767, "unfixed can draw upper boundary"); fixture.WaitDisplayedSeed(32767);
    DWORD allocation=g_RemoteSharedMem;
    Check(RestoreDirectHooks(), "restore unfixed");fixture.VerifyRestored(allocation);g_IsSeedActive=false;
    fixture.Invoke(0xEE000000);
    Check(StartSeedMode(kDungeonFixedMode,true), "select new fixed mode");
    checkTurns(true);
    allocation=g_RemoteSharedMem;
    StopForceThread();
    auto read=[&](DWORD offset){DWORD v;Check(ReadRemote(g_RemoteSharedMem+offset,&v,4),"read shared state");return v;};
    Check(read(0)==MAXDWORD && read(24)==0 && fixture.Invoke(42)==42, "fixed waits for entry");
    fixture.Invoke(0xEE000001);
    DWORD seed=read(0), state=read(20);
    Check(seed<=32767 && read(24)==1 && fixture.Invoke(42)==seed, "entry draws within full range synchronously");
    CheckCompleteSeedPool();
    std::vector<int> remotePool(g_SeedPool.size());
    Check(ReadRemote(g_RemoteSharedMem+kCandidatePoolOffset, remotePool.data(), remotePool.size()*sizeof(int)) &&
          remotePool==g_SeedPool, "dungeon hook receives every candidate");
    fixture.Invoke(0xEE000002);fixture.Invoke(0xEE000003);
    Check(read(0)==seed && read(20)==state && read(24)==1, "fixed holds across floors");
    fixture.Invoke(0xEE000000);fixture.Invoke(0xEE000001);
    Check(read(24)==2 && read(20)!=state, "next dungeon draws again");
    Check(RestoreDirectHooks(), "restore new fixed");fixture.VerifyRestored(allocation);g_IsSeedActive=false;
    fixture.Invoke(0xEE000000);
    Check(StartSeedMode(kDungeonFixedMode,true),"fixed full pool");
    SetNextDungeonDraw(0);fixture.Invoke(0xEE000001);
    Check(fixture.Invoke(42)==0,"fixed raw zero");fixture.WaitDisplayedSeed(0);
    Check(StartSeedMode(kDungeonFixedMode,true),"fixed reselect mid-run");
    CheckCompleteSeedPool();
    Check(fixture.Invoke(42)==0,"mid-run fixed preserves current seed");
    SetNextDungeonDraw(32767);
    fixture.Invoke(0xEE000000);fixture.Invoke(0xEE000001);
    Check(fixture.Invoke(42)==32767,"next dungeon can draw upper boundary");fixture.WaitDisplayedSeed(32767);
    allocation=g_RemoteSharedMem;
    Check(RestoreDirectHooks(),"final restoration");fixture.VerifyRestored(allocation);
    WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(NULL);cls.lpfnWndProc=WndProc;cls.lpszClassName=L"SeedPlus.LifecycleTest";
    RegisterClassW(&cls);
    g_hMainWnd=CreateWindowW(cls.lpszClassName,L"SeedPlus",0,0,0,0,0,HWND_MESSAGE,NULL,cls.hInstance,NULL);
    Check(g_hMainWnd && !IsWindowVisible(g_hMainWnd),"production owner is message only");
    Check(!StartSeedMode(0),"numeric fixed mode unavailable");
    Check(StartSeedMode(1),"lifecycle active mode");
    checkTurns(true);
    allocation=g_RemoteSharedMem;
    StopForceThread();CloseHandle(g_hGameProcess);
    g_hGameProcess=OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,fixture.process.dwProcessId);
    Check(g_hGameProcess!=NULL,"read-only handle for restoration failure");
    SendMessageW(g_hMainWnd,WM_CLOSE,0,0);
    checkTurns(false);
    Check(IsWindow(g_hMainWnd) && !g_TestError.empty(),"failed restoration keeps owner alive for retry");
    CloseHandle(g_hGameProcess);g_hGameProcess=OpenProcess(PROCESS_ALL_ACCESS,FALSE,fixture.process.dwProcessId);
    SendMessageW(g_hMainWnd,WM_CLOSE,0,0);
    Check(!IsWindow(g_hMainWnd),"successful restoration exits owner");fixture.VerifyRestored(allocation);
    g_GameMenu.Shutdown();
    // Exercise production lifetime handling, including the previously skipped
    // g_HandlingMenu path. Every process is an isolated test fixture.
    for (int mode : {2, 1, kDungeonFixedMode}) {
        MSG pending; while (PeekMessageW(&pending,NULL,0,0,PM_REMOVE)) {}
        Fixture exited;
        g_IsSeedActive=false;g_HandlingMenu=false;
        g_hMainWnd=CreateWindowW(cls.lpszClassName,L"SeedPlus",0,0,0,0,0,HWND_MESSAGE,NULL,cls.hInstance,NULL);
        g_GameMenu.SetOwner(g_hMainWnd);
        Check(g_GameMenu.TrackProcess(exited.process.dwProcessId),"track process for automatic tool exit");
        if(mode!=2) Check(StartSeedMode(mode,mode==kDungeonFixedMode),"activate lifecycle mode");
        // A forged or stale notification must never close a running session.
        SendMessageW(g_hMainWnd,GameMenu::kProcessExitedMessage,exited.process.dwProcessId,0);
        Check(IsWindow(g_hMainWnd),"live process ignores exit notification");
        g_HandlingMenu=true;
        CloseHandle(exited.input);exited.input=NULL;
        Check(WaitForSingleObject(exited.process.hProcess,5000)==WAIT_OBJECT_0,"game fixture exits");
        if(mode==kDungeonFixedMode) {
            // No buttons are clicked: the exit notification must dismiss this
            // modal error dialog and close the message-only owner by itself.
            MessageBoxW(g_hMainWnd,L"Lifecycle test",L"SeedPlus test",MB_OK);
        } else {
            for(int i=0;i<200 && IsWindow(g_hMainWnd);++i) {
                while(PeekMessageW(&pending,NULL,0,0,PM_REMOVE)) {TranslateMessage(&pending);DispatchMessageW(&pending);}
                Sleep(5);
            }
        }
        Check(!IsWindow(g_hMainWnd),"game exit closes owner during menu/modal handling");
        Check(!g_hGameProcess && !g_hForceThread && !g_RemoteSharedMem && !g_GameMenu.ProcessId(),"game exit releases all tool resources");
        g_HandlingMenu=false;
    }
    puts("PASS: game exit in unselected, unfixed, fixed and modal error states; stale notifications ignored");
    MSG pending; while (PeekMessageW(&pending,NULL,0,0,PM_REMOVE)) {}
    g_hMainWnd=CreateWindowW(cls.lpszClassName,L"SeedPlus",0,0,0,0,0,HWND_MESSAGE,NULL,cls.hInstance,NULL);
    g_GameMenu.SetOwner(g_hMainWnd);g_TestError.clear();
    Check(RequireRunningGame(g_hMainWnd,123) && IsWindow(g_hMainWnd) && g_TestError.empty(),"detected game does not show missing-game message");
    static int noticeCount=0;
    g_TestStatusCallback=[] {
        Check(++noticeCount==1,"missing-game notice is shown exactly once");
        // Model the nested message loop inside a modal message box, including
        // timer messages queued before KillTimer and direct reentry.
        for(int i=0;i<5;++i) SendMessageW(g_hMainWnd,WM_TIMER,GameMenu::kMonitorTimer,0);
        Check(!RequireRunningGame(g_hMainWnd,0),"nested startup notification ignored");
        Check(IsWindow(g_hMainWnd),"owner remains until original notice is dismissed");
    };
    SetTimer(g_hMainWnd,GameMenu::kMonitorTimer,500,NULL);
    Check(!RequireRunningGame(g_hMainWnd,0),"no-game startup rejected");
    g_TestStatusCallback=nullptr;
    Check(noticeCount==1,"only one notice across reentrant timer dispatches");
    Check(!IsWindow(g_hMainWnd) && g_TestError.find(L"先に女剣士アスカ見参！を起動")!=std::wstring::npos,"no-game startup reports reason and destroys owner");
    Check(!g_GameMenu.ProcessId() && !g_hForceThread && !g_hGameProcess,"no resident resources after no-game startup");
    puts("PASS: no game displays guidance and exits instead of waiting");
    puts("PASS: startup, full 0-32767 range, both modes, reselection, dungeon entry, boundary seeds, exact patch restoration");
    return 0;
}
