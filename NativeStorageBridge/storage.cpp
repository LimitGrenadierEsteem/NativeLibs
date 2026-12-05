#include <windows.h>
#include <dstorage.h>
#include <wrl/client.h>
#include <memory>
#include <new>
#include <vector>
using Microsoft::WRL::ComPtr;
struct NativeFile { ComPtr<IDStorageFile> file; };
struct Reader {
    ComPtr<IDStorageFactory> factory;
    ComPtr<IDStorageQueue1> queue;
    ComPtr<IDStorageStatusArray> status;
    HANDLE event = nullptr;
    ~Reader() { if(event) CloseHandle(event); }
};
static HRESULT last_error() noexcept {
    const DWORD e = GetLastError();
    return e ? HRESULT_FROM_WIN32(e) : E_FAIL;
}
static bool same_file(const BY_HANDLE_FILE_INFORMATION& a, const BY_HANDLE_FILE_INFORMATION& b) noexcept {
    return a.dwVolumeSerialNumber == b.dwVolumeSerialNumber &&
        a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow;
}
extern "C" __declspec(dllexport) HRESULT WINAPI NativeStorageOpen(HANDLE original, void** result) noexcept {
    if (!result) return E_POINTER;
    *result = nullptr;
    if (!original || original == INVALID_HANDLE_VALUE) return E_INVALIDARG;
    try {
        BY_HANDLE_FILE_INFORMATION before{}, after{};
        if (!GetFileInformationByHandle(original, &before)) return last_error();
        DWORD n = GetFinalPathNameByHandleW(original, nullptr, 0, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        if (!n || n > 32768) return E_FAIL;
        std::vector<wchar_t> path(n);
        DWORD got = GetFinalPathNameByHandleW(original, path.data(), n, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        if (!got || got >= n) return E_FAIL;
        ComPtr<IDStorageFactory> factory;
        HRESULT hr = DStorageGetFactory(IID_PPV_ARGS(&factory));
        if (FAILED(hr)) return hr;
        auto file = std::make_unique<NativeFile>();
        hr = factory->OpenFile(path.data(), IID_PPV_ARGS(&file->file));
        if (FAILED(hr)) return hr;
        hr = file->file->GetFileInformation(&after);
        if (FAILED(hr)) return hr;
        if (!same_file(before, after)) return HRESULT_FROM_WIN32(ERROR_FILE_INVALID);
        *result = file.release();
        return S_OK;
    } catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
      catch (...) { return E_FAIL; }
}
extern "C" __declspec(dllexport) void WINAPI NativeStorageClose(void* file) noexcept {
    delete static_cast<NativeFile*>(file);
}
extern "C" __declspec(dllexport) HRESULT WINAPI NativeStorageCreateReader(void** result) noexcept {
    if (!result) return E_POINTER;
    *result = nullptr;
    try {
        auto r = std::make_unique<Reader>();
        HRESULT hr = DStorageGetFactory(IID_PPV_ARGS(&r->factory));
        if (FAILED(hr)) return hr;
        DSTORAGE_QUEUE_DESC desc{};
        desc.SourceType = DSTORAGE_REQUEST_SOURCE_FILE;
        desc.Capacity = 128;
        desc.Priority = DSTORAGE_PRIORITY_NORMAL;
        hr = r->factory->CreateQueue(&desc, IID_PPV_ARGS(&r->queue));
        if (FAILED(hr)) return hr;
        hr = r->factory->CreateStatusArray(1, "Asteria native read", IID_PPV_ARGS(&r->status));
        if (FAILED(hr)) return hr;
        r->event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!r->event) return last_error();
        *result = r.release();
        return S_OK;
    } catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
      catch (...) { return E_FAIL; }
}
extern "C" __declspec(dllexport) void WINAPI NativeStorageReleaseReader(void* reader) noexcept {
    delete static_cast<Reader*>(reader);
}
// Synchronous adapter for a worker-owned scratch buffer. One caller per
// Reader. File may be shared across workers; it lives until all reads end.
// Never returns while the native queue can still write to the destination.
extern "C" __declspec(dllexport) HRESULT WINAPI NativeStorageRead(
    void* reader, void* file, UINT64 offset, void* destination, UINT32 bytes) noexcept {
    if (!reader || !file || (!destination && bytes)) return E_INVALIDARG;
    if (!bytes) return S_OK;
    auto& r = *static_cast<Reader*>(reader);
    auto& f = *static_cast<NativeFile*>(file);
    BY_HANDLE_FILE_INFORMATION info{};
    HRESULT hr = f.file->GetFileInformation(&info);
    if (FAILED(hr)) return hr;
    const UINT64 size = (static_cast<UINT64>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    if (offset > size || bytes > size - offset) return HRESULT_FROM_WIN32(ERROR_HANDLE_EOF);
    if (!ResetEvent(r.event)) return last_error();
    DSTORAGE_REQUEST request{};
    request.Options.SourceType = DSTORAGE_REQUEST_SOURCE_FILE;
    request.Options.DestinationType = DSTORAGE_REQUEST_DESTINATION_MEMORY;
    request.Options.CompressionFormat = DSTORAGE_COMPRESSION_FORMAT_NONE;
    request.Source.File.Source = f.file.Get();
    request.Source.File.Offset = offset;
    request.Source.File.Size = bytes;
    request.Destination.Memory.Buffer = destination;
    request.Destination.Memory.Size = bytes;
    r.queue->EnqueueRequest(&request);
    r.queue->EnqueueStatus(r.status.Get(), 0);
    r.queue->EnqueueSetEvent(r.event);
    r.queue->Submit();
    DWORD wait = WaitForSingleObject(r.event, INFINITE);
    // If a wait failed, don't let the caller free the destination or reuse
    // this event before the queue signals it. This path is not recoverable
    // safely by immediately returning to Rust's fallback.
    if (wait != WAIT_OBJECT_0) {
        // The event is private and remains open. A failed wait indicates an
        // unexpected OS failure; keep the worker and its buffer alive.
        do { Sleep(1); wait = WaitForSingleObject(r.event, 1000); }
        while (wait != WAIT_OBJECT_0);
    }
    return r.status->GetHResult(0);
}
