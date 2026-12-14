#include "RemainingTurns.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
// Reserve the game's fixed address before the child CRT/heap initializes.
// Reserving it inside main is unreliable because Windows may already use it.
int RunIsolatedTest() {
 std::vector<wchar_t> file(32768);
 DWORD length=GetModuleFileNameW(NULL,file.data(),static_cast<DWORD>(file.size()));
 if(!length || length>=file.size()) return 1;
 std::wstring command=L"\""+std::wstring(file.data())+L"\" --fixture";
 STARTUPINFOW start{sizeof(start)};
 start.dwFlags=STARTF_USESTDHANDLES;
 start.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
 start.hStdOutput=GetStdHandle(STD_OUTPUT_HANDLE);
 start.hStdError=GetStdHandle(STD_ERROR_HANDLE);
 PROCESS_INFORMATION process{};
 if(!CreateProcessW(NULL,&command[0],NULL,NULL,TRUE,CREATE_SUSPENDED|CREATE_NO_WINDOW,
                    NULL,NULL,&start,&process)) return 1;
 void* slot=VirtualAllocEx(process.hProcess,(void*)0xb30000,0x10000,
                          MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
 bool started=slot==(void*)0xb30000 && ResumeThread(process.hThread)!=DWORD(-1);
 DWORD result=1;
 if(started && WaitForSingleObject(process.hProcess,30000)==WAIT_OBJECT_0) {
  GetExitCodeProcess(process.hProcess,&result);
 } else {
  fputs("FAIL: isolated remaining-turns fixture could not start or finish\n",stderr);
  TerminateProcess(process.hProcess,1);
  WaitForSingleObject(process.hProcess,5000);
 }
 CloseHandle(process.hThread);CloseHandle(process.hProcess);
 return static_cast<int>(result);
}
int main(int argc,char**){
 if(argc==1) return RunIsolatedTest();
 auto slot=VirtualAlloc((void*)0xb30000,0x10000,MEM_COMMIT,PAGE_READWRITE);assert(slot==(void*)0xb30000);
 auto state=(BYTE*)VirtualAlloc(nullptr,0x70000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);assert(state);
 auto module=(BYTE*)VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);assert(module);
 *(DWORD*)0xb3d4c4=(DWORD)(uintptr_t)state;*(DWORD*)(state+0x6aa00+85*4)=(DWORD)(uintptr_t)module;
 BYTE* base=module+16;*(WORD*)(base+(0x5c3&63)*2)=0x80;*(WORD*)(base+0x80)=0x5c3;*(DWORD*)(base+0x82)=0x100;
 const BYTE expected[]={0x1e,0xc8,7,0x1f,0xc8,7,0xb8,0,0,0x20,0xc8,7,0xb8,0,0};memcpy(base+0x100,expected,15);
 RemainingTurns turns;assert(!turns.Enabled());assert(turns.Enable(GetCurrentProcessId()));assert(turns.Enabled());assert(!base[0x101]&&!base[0x102]);
 RemainingTurns other;assert(!other.Enable(GetCurrentProcessId()));assert(!other.Enabled());
 assert(turns.Disable());assert(!turns.Enabled());assert(!memcmp(base+0x100,expected,15));assert(turns.Disable());
 assert(turns.Enable(GetCurrentProcessId()));base[0x105]^=1;assert(!turns.Disable());assert(turns.Enabled());base[0x105]^=1;assert(turns.Disable());
 *(WORD*)(base+0x80)=0xffff;assert(!turns.Enable(GetCurrentProcessId()));assert(!turns.Enabled());
 VirtualFree(module,0,MEM_RELEASE);VirtualFree(state,0,MEM_RELEASE);VirtualFree(slot,0,MEM_RELEASE);
 puts("PASS: remaining turns defaults, enable, disable/restore, competing patch rejection, failed restore retention, missing label. No game accessed.");
}
