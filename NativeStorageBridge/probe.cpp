#include <windows.h>
#include <cstdio>
#include <vector>
#include <thread>
#include <atomic>
#include <algorithm>
extern "C" __declspec(dllimport) HRESULT WINAPI NativeStorageOpen(HANDLE, void**) noexcept;
extern "C" __declspec(dllimport) void WINAPI NativeStorageClose(void*) noexcept;
extern "C" __declspec(dllimport) HRESULT WINAPI NativeStorageCreateReader(void**) noexcept;
extern "C" __declspec(dllimport) void WINAPI NativeStorageReleaseReader(void*) noexcept;
extern "C" __declspec(dllimport) HRESULT WINAPI NativeStorageRead(void*, void*, UINT64, void*, UINT32) noexcept;
int main() {
    constexpr size_t n=2u<<20;
    std::vector<unsigned char> expected(n);
    for(size_t i=0;i<n;++i) expected[i]=static_cast<unsigned char>((i*31)^(i>>10));
    const wchar_t* name=L"native-storage-bridge-probe.bin";
    HANDLE w=CreateFileW(name,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(w==INVALID_HANDLE_VALUE) return 1;
    DWORD wrote=0; bool ok=WriteFile(w,expected.data(),static_cast<DWORD>(n),&wrote,nullptr)&&wrote==n; CloseHandle(w);
    if(!ok) return 2;
    HANDLE h=CreateFileW(name,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h==INVALID_HANDLE_VALUE) return 3;
    void* file=nullptr;
    HRESULT hr=NativeStorageOpen(h,&file);
    if(FAILED(hr)){printf("open %08lx\n",static_cast<unsigned long>(hr));CloseHandle(h);return 4;}
    std::atomic<int> errors{0};
    auto worker=[&](unsigned id) {
        void* reader=nullptr;
        HRESULT code=NativeStorageCreateReader(&reader);
        if(FAILED(code)){++errors;return;}
        std::vector<unsigned char> data(65539,0);
        for(unsigned i=0;i<12;++i) {
            const size_t offset=id*131072+i*997;
            code=NativeStorageRead(reader,file,offset,data.data(),static_cast<UINT32>(data.size()));
            if(FAILED(code)||!std::equal(data.begin(),data.end(),expected.begin()+offset)) {
                printf("read failure worker %u hr=%08lx\n",id,static_cast<unsigned long>(code));++errors;break;
            }
        }
        code=NativeStorageRead(reader,file,n-5,data.data(),10);
        if(code!=HRESULT_FROM_WIN32(ERROR_HANDLE_EOF))++errors;
        if(FAILED(NativeStorageRead(reader,file,n,nullptr,0)))++errors;
        // Verify reader/queue remains valid after an invalid request.
        code=NativeStorageRead(reader,file,0,data.data(),static_cast<UINT32>(data.size()));
        if(FAILED(code)||!std::equal(data.begin(),data.end(),expected.begin()))++errors;
        NativeStorageReleaseReader(reader);
    };
    std::vector<std::thread> threads;
    for(unsigned i=0;i<4;++i) threads.emplace_back(worker,i);
    for(auto& t:threads)t.join();
    NativeStorageClose(file);CloseHandle(h);DeleteFileW(name);
    if(errors){printf("FAIL errors=%d\n",errors.load());return 5;}
    puts("PASS four independent native queues, 52 exact unaligned reads, EOF rejection, empty reads and queue reuse");
    return 0;
}
