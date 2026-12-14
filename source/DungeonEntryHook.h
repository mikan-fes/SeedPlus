#pragma once
#include <windows.h>
#include <vector>
#include <cassert>

// The script's WORD assignment at 004DD7D6 writes [esi+edx*2+150].
// Observe the destination, not an assumed entity pointer or script variable ID.
constexpr DWORD kDungeonWriteHookAddress = 0x004DD7D6;
constexpr DWORD kDungeonFloorOffset = 0x1550;
constexpr DWORD kEntryTrampolineOffset = 0x400;
constexpr DWORD kCandidatePoolOffset = 0x1000;
constexpr DWORD kRemoteAllocationSize = kCandidatePoolOffset + 65536 * sizeof(DWORD);
constexpr int kDungeonFixedMode = 3;
constexpr BYTE kExpectedDungeonWrite[8] = {0x66, 0x89, 0x84, 0x56, 0x50, 0x01, 0x00, 0x00};

inline std::vector<BYTE> BuildDungeonEntryCode(DWORD remote, DWORD rootAddress,
    DWORD dataOffset, DWORD candidateCount) {
    assert(candidateCount > 0 && candidateCount <= 65536);
    std::vector<BYTE> code;
    auto bytes = [&](std::initializer_list<BYTE> values) { code.insert(code.end(), values); };
    auto dword = [&](DWORD v) { for (int i=0; i<4; ++i) code.push_back(BYTE(v >> (8*i))); };
    auto jump = [&](BYTE condition) { bytes({0x0F, condition}); size_t at=code.size(); dword(0); return at; };
    auto bind = [&](size_t at, size_t target) {
        DWORD rel=DWORD(target-at-4);
        for (int i=0; i<4; ++i) code[at+i]=BYTE(rel >> (8*i));
    };
    bytes({0x9C, 0x60});                             // pushfd; pushad
    bytes({0x8D,0xBC,0x56,0x50,0x01,0,0});          // lea edi,[esi+edx*2+150]
    bytes({0x8B,0x0D}); dword(rootAddress);           // mov ecx,[root]
    bytes({0x85,0xC9}); auto noRoot=jump(0x84);
    bytes({0x81,0xC1}); dword(dataOffset+kDungeonFloorOffset);
    bytes({0x39,0xCF}); auto unrelated=jump(0x85);    // cmp edi,ecx
    bytes({0x66,0x85,0xC0}); auto outside=jump(0x84); // test ax,ax
    bytes({0x66,0x3D,0xFF,0x7F}); auto invalid=jump(0x87);
    bytes({0x66,0x83,0x3F,0}); auto sameRun=jump(0x85); // old floor != 0

    // xorshift32 has states 1..UINT32_MAX. Rejection makes each candidate
    // equally represented over the state cycle; zero is never an RNG state.
    const size_t draw=code.size();
    bytes({0xA1}); dword(remote+20);
    bytes({0x89,0xC1,0xC1,0xE1,13,0x31,0xC8});      // x ^= x << 13
    bytes({0x89,0xC1,0xC1,0xE9,17,0x31,0xC8});      // x ^= x >> 17
    bytes({0x89,0xC1,0xC1,0xE1,5,0x31,0xC8});       // x ^= x << 5
    bytes({0xA3}); dword(remote+20);
    bytes({0x48,0x3D}); dword(MAXDWORD-(MAXDWORD % candidateCount)); // --x; cmp limit
    auto reject=jump(0x83); bind(reject,draw);
    bytes({0x31,0xD2,0xB9}); dword(candidateCount);  // xor edx,edx; mov ecx,N
    bytes({0xF7,0xF1});                             // div ecx
    bytes({0x8B,0x04,0x95}); dword(remote+kCandidatePoolOffset);
    bytes({0xA3}); dword(remote);
    bytes({0xA3}); dword(remote+4);
    bytes({0xFF,0x05}); dword(remote+24);            // entry draw counter
    bytes({0xE9}); size_t selected=code.size(); dword(0);

    bind(outside,code.size());
    bytes({0xC7,0x05}); dword(remote); dword(MAXDWORD);
    bytes({0xC7,0x05}); dword(remote+4); dword(MAXDWORD);
    const size_t done=code.size();
    for (size_t at : {noRoot, unrelated, invalid, sameRun, selected}) bind(at,done);
    bytes({0x61,0x9D});                             // popad; popfd
    code.insert(code.end(),std::begin(kExpectedDungeonWrite),std::end(kExpectedDungeonWrite));
    bytes({0xE9});
    dword(kDungeonWriteHookAddress+8-(remote+kEntryTrampolineOffset+DWORD(code.size())+4));
    assert(kEntryTrampolineOffset+code.size()<kCandidatePoolOffset);
    return code;
}
