#include <windows.h>
#include <dstorage.h>
#include <wrl/client.h>
#include <cstdio>
#include <vector>
using Microsoft::WRL::ComPtr;
int main(){
  ComPtr<IDStorageFactory> factory;
  HRESULT hr=DStorageGetFactory(IID_PPV_ARGS(&factory));
  if(FAILED(hr)){printf("factory %08lx\n",hr);return 1;}
  constexpr unsigned n=65536;
  std::vector<unsigned char> expected(n),actual(n);
  for(unsigned i=0;i<n;++i) expected[i]=(unsigned char)(i*31+7);
  wchar_t path[MAX_PATH]{};
  if(!GetFullPathNameW(L"storage-probe-data.bin",MAX_PATH,path,nullptr)) return 2;
  HANDLE f=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
  if(f==INVALID_HANDLE_VALUE)return 3;
  DWORD written=0;bool ok=WriteFile(f,expected.data(),n,&written,nullptr)&&written==n;CloseHandle(f);
  if(!ok)return 4;
  ComPtr<IDStorageFile> file;
  if(FAILED(hr=factory->OpenFile(path,IID_PPV_ARGS(&file)))){printf("open %08lx\n",hr);return 5;}
  DSTORAGE_QUEUE_DESC d{};d.SourceType=DSTORAGE_REQUEST_SOURCE_FILE;d.Capacity=128;d.Priority=DSTORAGE_PRIORITY_NORMAL;
  ComPtr<IDStorageQueue1> q;
  if(FAILED(hr=factory->CreateQueue(&d,IID_PPV_ARGS(&q)))){printf("queue %08lx\n",hr);return 6;}
  DSTORAGE_REQUEST r{};r.Options.SourceType=DSTORAGE_REQUEST_SOURCE_FILE;r.Options.DestinationType=DSTORAGE_REQUEST_DESTINATION_MEMORY;r.Source.File.Source=file.Get();r.Source.File.Size=n;r.Destination.Memory.Buffer=actual.data();r.Destination.Memory.Size=n;
  HANDLE e=CreateEventW(nullptr,FALSE,FALSE,nullptr);if(!e)return 7;
  q->EnqueueRequest(&r);q->EnqueueSetEvent(e);q->Submit();
  DWORD wait=WaitForSingleObject(e,10000);
  if(wait!=WAIT_OBJECT_0){printf("wait %lu\n",wait);return 8;}
  CloseHandle(e);
  if(actual!=expected){puts("data mismatch");return 9;}
  wchar_t module[MAX_PATH]{};
  GetModuleFileNameW(GetModuleHandleW(L"dstoragecore.dll"),module,MAX_PATH);
  printf("Native core: %ls\nPASS DirectStorage file -> CPU memory (65536 bytes)\n",module);
  return 0;
}
