#include "util.h"

#include "config.h"
#include "dialog.h"
#include "engine.h"
#include "wcxhead.h"

#include <cstring>
#include <new>
#include <string>
#include <vector>

namespace {

CRITICAL_SECTION g_callbackLock;
tProcessDataProcW g_progressW = nullptr;
tProcessDataProc g_progressA = nullptr;

struct CallbackCopy {
    tProcessDataProcW wide = nullptr;
    tProcessDataProc ansi = nullptr;
};

CallbackCopy CopyCallbacks() {
    EnterCriticalSection(&g_callbackLock);
    CallbackCopy copy{g_progressW, g_progressA};
    LeaveCriticalSection(&g_callbackLock);
    return copy;
}

std::wstring AcpToWide(const char* text) {
    if (!text) return {};
    const int n = MultiByteToWideChar(CP_ACP, 0, text, -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring out(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text, -1, out.data(), n);
    return out;
}

std::vector<wchar_t> AcpListToWide(const char* list) {
    if (!list || list[0] == '\0') return {0, 0};
    const char* end = list;
    while (*end) end += strlen(end) + 1;
    ++end;
    const int bytes = static_cast<int>(end - list);
    const int chars = MultiByteToWideChar(CP_ACP, 0, list, bytes, nullptr, 0);
    if (chars <= 0) return {0, 0};
    std::vector<wchar_t> out(static_cast<size_t>(chars));
    MultiByteToWideChar(CP_ACP, 0, list, bytes, out.data(), chars);
    return out;
}

bool CallProgress(const CallbackCopy& callback, const wchar_t* name, int size) {
    if (callback.wide) return callback.wide(const_cast<wchar_t*>(name), size) != 0;
    if (!callback.ansi) return true;
    if (!name) return callback.ansi(nullptr, size) != 0;
    const int n = WideCharToMultiByte(CP_ACP, 0, name, -1, nullptr, 0, nullptr, nullptr);
    std::string ansi(n > 1 ? static_cast<size_t>(n - 1) : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_ACP, 0, name, -1, ansi.data(), n, nullptr, nullptr);
    return callback.ansi(ansi.empty() ? nullptr : ansi.data(), size) != 0;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        SetDllInstance(instance);
        InitializeCriticalSection(&g_callbackLock);
        DisableThreadLibraryCalls(instance);
    } else if (reason == DLL_PROCESS_DETACH) {
        DeleteCriticalSection(&g_callbackLock);
    }
    return TRUE;
}

extern "C" {

int __stdcall GetPackerCaps() { return PK_CAPS_NEW | PK_CAPS_MULTIPLE | PK_CAPS_OPTIONS | PK_CAPS_HIDE; }

int __stdcall GetBackgroundFlags() { return BACKGROUND_PACK; }

void __stdcall PackSetDefaultParams(PackDefaultParamStruct* params) {
    if (params && params->DefaultIniName[0]) SetDefaultIniNameAnsi(params->DefaultIniName);
}

void __stdcall ConfigurePacker(HWND parent, HINSTANCE) { ShowConfigDialog(parent); }

void __stdcall SetProcessDataProc(HANDLE, tProcessDataProc callback) {
    EnterCriticalSection(&g_callbackLock);
    g_progressA = callback;
    LeaveCriticalSection(&g_callbackLock);
}

void __stdcall SetProcessDataProcW(HANDLE, tProcessDataProcW callback) {
    EnterCriticalSection(&g_callbackLock);
    g_progressW = callback;
    LeaveCriticalSection(&g_callbackLock);
}

void __stdcall SetChangeVolProc(HANDLE, tChangeVolProc) {}
void __stdcall SetChangeVolProcW(HANDLE, tChangeVolProcW) {}

HANDLE __stdcall OpenArchive(tOpenArchiveData* data) {
    if (data) data->OpenResult = E_NOT_SUPPORTED;
    return nullptr;
}

HANDLE __stdcall OpenArchiveW(tOpenArchiveDataW* data) {
    if (data) data->OpenResult = E_NOT_SUPPORTED;
    return nullptr;
}

int __stdcall ReadHeader(HANDLE, tHeaderData*) { return E_NOT_SUPPORTED; }
int __stdcall ReadHeaderEx(HANDLE, tHeaderDataEx*) { return E_NOT_SUPPORTED; }
int __stdcall ReadHeaderExW(HANDLE, tHeaderDataExW*) { return E_NOT_SUPPORTED; }
int __stdcall ProcessFile(HANDLE, int, char*, char*) { return E_NOT_SUPPORTED; }
int __stdcall ProcessFileW(HANDLE, int, WCHAR*, WCHAR*) { return E_NOT_SUPPORTED; }
int __stdcall CloseArchive(HANDLE) { return 0; }

BOOL __stdcall CanYouHandleThisFile(char*) { return FALSE; }
BOOL __stdcall CanYouHandleThisFileW(WCHAR*) { return FALSE; }

int __stdcall PackFilesW(WCHAR* packedFile, WCHAR* subPath, WCHAR* srcPath, WCHAR* addList, int flags) {
    try {
        const CallbackCopy callback = CopyCallbacks();
        CopyRequest request;
        request.packedFile = packedFile;
        request.subPath = subPath;
        request.srcPath = srcPath;
        request.addList = addList;
        request.flags = flags;
        request.progress = [callback](const wchar_t* name, int size) { return CallProgress(callback, name, size); };
        return RunCopy(request);
    } catch (const std::bad_alloc&) {
        return E_NO_MEMORY;
    } catch (...) {
        return E_EWRITE;
    }
}

int __stdcall PackFiles(char* packedFile, char* subPath, char* srcPath, char* addList, int flags) {
    std::wstring packed;
    std::wstring sub;
    std::wstring src;
    std::vector<wchar_t> list;
    if (packedFile) packed = AcpToWide(packedFile);
    if (subPath) sub = AcpToWide(subPath);
    if (srcPath) src = AcpToWide(srcPath);
    if (addList) list = AcpListToWide(addList);
    return PackFilesW(packedFile ? packed.data() : nullptr, subPath ? sub.data() : nullptr, srcPath ? src.data() : nullptr,
                      addList ? list.data() : nullptr, flags);
}

}  // extern "C"
