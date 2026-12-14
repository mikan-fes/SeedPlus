#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

// Same script patch as ManpokeiStop. Owns its handle independently of RNG hooks.
class RemainingTurns {
    HANDLE process_ = nullptr;
    DWORD root_ = 0, address_ = 0;
    bool enabled_ = false;
    inline static constexpr BYTE original_[15] = {0x1e,0xc8,7,0x1f,0xc8,7,0xb8,0,0,0x20,0xc8,7,0xb8,0,0};
    bool Read(DWORD a, void* p, SIZE_T n) const {
        SIZE_T got=0;return process_ && ReadProcessMemory(process_,(void*)(uintptr_t)a,p,n,&got) && got==n;
    }
    bool Word32(DWORD a,DWORD& v) const { return Read(a,&v,4); }
    bool Resolve(DWORD& root,DWORD& address) const {
        DWORD base=0,table=0,offset=0;
        if(!Word32(0xb3d4c4,root)||!root||!Word32(root+0x6aa00+85*4,base))return false;
        if(base)base+=16;
        else {if(!Word32(root+0x38,table)||!table||!Word32(table+85*8+4,offset))return false;base=table+offset+16;}
        WORD bucket=0;if(!Read(base+(0x5c3&63)*2,&bucket,2))return false;
        DWORD entry=base+bucket;
        for(int i=0;i<1024;++i,entry+=6){
            BYTE record[6];if(!Read(entry,record,6))return false;
            WORD label;memcpy(&label,record,2);if(label==0xffff)return false;
            if(label==0x5c3){memcpy(&offset,record+2,4);if(offset>0x1000000)return false;address=base+offset;return true;}
        }return false;
    }
    bool Matches(bool patched) const {
        BYTE data[15],expected[15];memcpy(expected,original_,15);
        if(patched)expected[1]=expected[2]=0;
        return Read(address_,data,15)&&!memcmp(data,expected,15);
    }
    bool Write(bool patched) {
        BYTE operand[2]={patched?BYTE(0):BYTE(0xc8),patched?BYTE(0):BYTE(7)};
        SIZE_T written=0;
        return WriteProcessMemory(process_,(void*)(uintptr_t)(address_+1),operand,2,&written)&&written==2&&Matches(patched);
    }
    void Release(){if(process_)CloseHandle(process_);process_=nullptr;enabled_=false;root_=address_=0;}
public:
    bool Enabled() const{return enabled_;}
    bool Enable(DWORD pid){
        if(enabled_)return true;
        process_=OpenProcess(PROCESS_VM_READ|PROCESS_VM_WRITE|PROCESS_VM_OPERATION|PROCESS_QUERY_INFORMATION|SYNCHRONIZE,FALSE,pid);
        if(!process_)return false;
        if(!Resolve(root_,address_)||!Matches(false)){Release();return false;}
        // Retain ownership even on a partial write so shutdown can restore it.
        enabled_=true;
        if(Write(true))return true;
        Disable();return false;
    }
    bool Disable(){
        if(!process_)return true;
        if(WaitForSingleObject(process_,0)==WAIT_OBJECT_0){Release();return true;}
        DWORD root=0,address=0;
        if(!Resolve(root,address)||root!=root_||address!=address_)return false;
        if(Matches(false)){Release();return true;}
        // Only our two operand bytes may differ, including a partial write.
        BYTE data[15];if(!Read(address_,data,15)||data[0]!=original_[0]||memcmp(data+3,original_+3,12)||
            (data[1]!=0&&data[1]!=0xc8)||(data[2]!=0&&data[2]!=7))return false;
        if(!Write(false))return false;
        Release();return true;
    }
};
