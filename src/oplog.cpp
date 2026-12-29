#include "oplog.h"

#include "paths.h"

#include <cwchar>

std::wstring DescribeRobocopyCode(unsigned code) {
    if (code == 0) return L"копировать было нечего";
    std::wstring text;
    auto add = [&](const wchar_t* part) {
        if (!text.empty()) text += L"; ";
        text += part;
    };
    if (code & 1u) add(L"файлы скопированы");
    if (code & 2u) add(L"в назначении есть лишние объекты");
    if (code & 4u) add(L"несовпадения");
    if (code & 8u) add(L"часть файлов не скопирована");
    if (code & 16u) add(L"серьёзная ошибка");
    if (code > 31u) add(L"аварийное завершение");
    if (text.empty()) text = L"код " + std::to_wstring(code);
    return text;
}

bool WriteOpLog(const OpLogInfo& info) {
    const std::wstring path = DefaultOpLogPath();
    const std::wstring parent = ParentPath(path);
    if (!parent.empty() && !EnsureDirectory(parent)) return false;

    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t stamp[32];
    swprintf(stamp, 32, L"%04u-%02u-%02u %02u:%02u:%02u", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    const unsigned long long decis = info.elapsedMs / 100;
    const auto duration = std::to_wstring(decis / 10) + L"." + std::to_wstring(decis % 10);

    std::wstring body = stamp;
    body += L"\r\nИсточник: ";
    body += info.source;
    body += L"\r\nНазначение: ";
    body += info.destination;
    body += L"\r\nПараметры: профиль=";
    body += ProfileLabel(info.settings.profile);
    body += L", потоки=";
    body += std::to_wstring(info.settings.threads);
    body += info.settings.unbuffered ? L", /J=вкл" : L", /J=выкл";
    body += info.settings.restartable ? L", /Z=вкл" : L", /Z=выкл";
    body += L", /R=";
    body += std::to_wstring(info.settings.retries);
    body += L", /W=";
    body += std::to_wstring(info.settings.waitSec);
    body += L", совпадение=";
    body += ConflictLabel(info.settings.conflict);
    body += info.settings.dataOnly ? L", только содержимое" : L", дата и атрибуты";
    body += info.settings.detailLog ? L", подробный журнал=хранить" : L", подробный журнал=не хранить";
    body += L"\r\nФайлов: ";
    body += std::to_wstring(info.files);
    body += L"\r\nОшибок: ";
    body += std::to_wstring(info.errors);
    body += L"\r\nДлительность: ";
    body += duration;
    body += L" с\r\nКод: ";
    if (info.hasRobocopyCode) {
        body += std::to_wstring(info.robocopyCode);
        body += L" (";
        body += DescribeRobocopyCode(info.robocopyCode);
        body += L")";
    } else {
        body += L"отказ плагина ";
        body += std::to_wstring(info.pluginCode);
        if (info.note && info.note[0]) {
            body += L" (";
            body += info.note;
            body += L")";
        }
    }
    body += L"\r\n----\r\n";

    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\RobocopyWCX.oplog");
    if (!mutex) return false;
    const DWORD wait = WaitForSingleObject(mutex, 10000);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
        CloseHandle(mutex);
        return false;
    }

    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
        return false;
    }
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    DWORD written = 0;
    bool ok = true;
    if (size.QuadPart == 0) {
        const unsigned char bom[2] = {0xFF, 0xFE};
        ok = WriteFile(file, bom, 2, &written, nullptr) && written == 2;
    }
    if (ok) {
        const DWORD bytes = static_cast<DWORD>(body.size() * sizeof(wchar_t));
        ok = WriteFile(file, body.data(), bytes, &written, nullptr) && written == bytes;
    }
    CloseHandle(file);
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    return ok;
}
