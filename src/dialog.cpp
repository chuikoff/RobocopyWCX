#include "dialog.h"

#include "config.h"
#include "resource.h"

#include <cwchar>

namespace {

void SetText(HWND hwnd, int id, const wchar_t* text) { SetDlgItemTextW(hwnd, id, text); }

void ApplyProfileThreads(HWND hwnd) {
    const int sel = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_PROFILE, CB_GETCURSEL, 0, 0));
    const bool custom = sel == static_cast<int>(Profile::Custom);
    SendDlgItemMessageW(hwnd, IDC_THREADS, EM_SETREADONLY, custom ? FALSE : TRUE, 0);
    if (!custom && sel >= 0 && sel <= static_cast<int>(Profile::Max)) {
        SetDlgItemInt(hwnd, IDC_THREADS, static_cast<UINT>(ProfileThreads(static_cast<Profile>(sel))), FALSE);
    }
}

void Fill(HWND hwnd, const Settings& settings) {
    SendDlgItemMessageW(hwnd, IDC_PROFILE, CB_SETCURSEL, static_cast<WPARAM>(settings.profile), 0);
    SetDlgItemInt(hwnd, IDC_THREADS, static_cast<UINT>(settings.threads), FALSE);
    CheckDlgButton(hwnd, IDC_UNBUFFERED, settings.unbuffered ? BST_CHECKED : BST_UNCHECKED);
    SendDlgItemMessageW(hwnd, IDC_CONFLICT, CB_SETCURSEL, static_cast<WPARAM>(settings.conflict), 0);
    SetDlgItemInt(hwnd, IDC_RETRIES, static_cast<UINT>(settings.retries), FALSE);
    SetDlgItemInt(hwnd, IDC_PAUSE, static_cast<UINT>(settings.waitSec), FALSE);
    CheckDlgButton(hwnd, IDC_RESTARTABLE, settings.restartable ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwnd, IDC_DATAONLY, settings.dataOnly ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwnd, IDC_DETAILLOG, settings.detailLog ? BST_CHECKED : BST_UNCHECKED);
    ApplyProfileThreads(hwnd);
    if (settings.profile == Profile::Custom) SetDlgItemInt(hwnd, IDC_THREADS, static_cast<UINT>(settings.threads), FALSE);
}

bool ReadIntRange(HWND hwnd, int id, int lo, int hi, int& value) {
    BOOL ok = FALSE;
    const UINT raw = GetDlgItemInt(hwnd, id, &ok, FALSE);
    if (!ok || static_cast<int>(raw) < lo || static_cast<int>(raw) > hi) return false;
    value = static_cast<int>(raw);
    return true;
}

INT_PTR CALLBACK DlgProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM) {
    switch (msg) {
    case WM_INITDIALOG: {
        wchar_t title[64];
        swprintf(title, 64, L"Robocopy WCX %d.%d", RBC_VERSION_MAJOR, RBC_VERSION_MINOR);
        SetWindowTextW(hwnd, title);
        SetText(hwnd, IDC_GRP_PERF, L"Производительность");
        SetText(hwnd, IDC_LBL_PROFILE, L"Профиль:");
        SetText(hwnd, IDC_LBL_THREADS, L"Потоки:");
        SetText(hwnd, IDC_LBL_RANGE, L"1–128");
        SetText(hwnd, IDC_UNBUFFERED, L"Небуферизованный ввод-вывод (/J) — для больших файлов, мелкие может замедлить");
        SetText(hwnd, IDC_HINT_MT,
                L"На локальном SSD в замере быстрее всего были 8 потоков. 32 потока на том же диске копировали в несколько раз дольше. Больше потоков полезно по сети. 128 почти никогда не нужны.");
        SetText(hwnd, IDC_DATAONLY, L"Только содержимое (/COPY:D, /NODCOPY)");
        SetText(hwnd, IDC_HINT_DATA,
                L"Быстрее, когда файлов много и они мелкие. Дата изменения и атрибуты исходников не сохраняются.");
        SetText(hwnd, IDC_DETAILLOG, L"Хранить подробный журнал в TEMP");
        SetText(hwnd, IDC_HINT_LOG,
                L"Прогресс по файлам есть и без флажка. Флажок только оставляет список в TEMP и немного замедляет копирование множества мелких файлов.");
        SetText(hwnd, IDC_GRP_EXTRA, L"Дополнительные параметры");
        SetText(hwnd, IDC_LBL_CONFLICT, L"При совпадении:");
        SetText(hwnd, IDC_LBL_RETRIES, L"Повторы:");
        SetText(hwnd, IDC_LBL_WAIT, L"Пауза, с:");
        SetText(hwnd, IDC_RESTARTABLE, L"Возобновляемое копирование (/Z)");
        SetText(hwnd, IDC_HINT_CANCEL,
                L"При отмене текущий файл может остаться недописанным. /Z позволяет продолжить его при следующем запуске. Точки соединения NTFS не копируются (/XJ). Перемещение исходников не поддерживается.");
        SetText(hwnd, IDC_DEFAULT, L"По умолчанию");
        SetText(hwnd, IDOK, L"ОК");
        SetText(hwnd, IDCANCEL, L"Отмена");
        for (int i = 0; i <= static_cast<int>(Profile::Custom); ++i) {
            SendDlgItemMessageW(hwnd, IDC_PROFILE, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ProfileLabel(static_cast<Profile>(i))));
        }
        for (int i = 0; i <= static_cast<int>(Conflict::Default); ++i) {
            SendDlgItemMessageW(hwnd, IDC_CONFLICT, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ConflictLabel(static_cast<Conflict>(i))));
        }
        SendDlgItemMessageW(hwnd, IDC_THREADS, EM_SETLIMITTEXT, 3, 0);
        SendDlgItemMessageW(hwnd, IDC_RETRIES, EM_SETLIMITTEXT, 3, 0);
        SendDlgItemMessageW(hwnd, IDC_PAUSE, EM_SETLIMITTEXT, 3, 0);
        Fill(hwnd, LoadSettings());
        return TRUE;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wparam);
        const int code = HIWORD(wparam);
        if (id == IDC_PROFILE && code == CBN_SELCHANGE) {
            ApplyProfileThreads(hwnd);
            return TRUE;
        }
        if (id == IDC_DEFAULT) {
            Fill(hwnd, DefaultSettings());
            return TRUE;
        }
        if (id == IDCANCEL) {
            EndDialog(hwnd, 0);
            return TRUE;
        }
        if (id == IDOK) {
            Settings settings;
            const int profile = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_PROFILE, CB_GETCURSEL, 0, 0));
            const int conflict = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_CONFLICT, CB_GETCURSEL, 0, 0));
            if (profile < 0 || profile > static_cast<int>(Profile::Custom) || conflict < 0 || conflict > static_cast<int>(Conflict::Default)) {
                return TRUE;
            }
            settings.profile = static_cast<Profile>(profile);
            settings.conflict = static_cast<Conflict>(conflict);
            if (settings.profile == Profile::Custom) {
                if (!ReadIntRange(hwnd, IDC_THREADS, 1, 128, settings.threads)) {
                    MessageBoxW(hwnd, L"Число потоков должно быть от 1 до 128.", L"Robocopy WCX", MB_OK | MB_ICONWARNING);
                    return TRUE;
                }
            } else {
                settings.threads = ProfileThreads(settings.profile);
            }
            if (!ReadIntRange(hwnd, IDC_RETRIES, 0, 100, settings.retries)) {
                MessageBoxW(hwnd, L"Число повторов должно быть от 0 до 100.", L"Robocopy WCX", MB_OK | MB_ICONWARNING);
                return TRUE;
            }
            if (!ReadIntRange(hwnd, IDC_PAUSE, 0, 600, settings.waitSec)) {
                MessageBoxW(hwnd, L"Пауза должна быть от 0 до 600 секунд.", L"Robocopy WCX", MB_OK | MB_ICONWARNING);
                return TRUE;
            }
            settings.unbuffered = IsDlgButtonChecked(hwnd, IDC_UNBUFFERED) == BST_CHECKED;
            settings.restartable = IsDlgButtonChecked(hwnd, IDC_RESTARTABLE) == BST_CHECKED;
            settings.dataOnly = IsDlgButtonChecked(hwnd, IDC_DATAONLY) == BST_CHECKED;
            settings.detailLog = IsDlgButtonChecked(hwnd, IDC_DETAILLOG) == BST_CHECKED;
            SaveSettings(settings);
            EndDialog(hwnd, 1);
            return TRUE;
        }
        break;
    }
    }
    return FALSE;
}

}  // namespace

void ShowConfigDialog(HWND parent) {
    HINSTANCE instance = DllInstance();
    ACTCTXW context{};
    context.cbSize = sizeof(context);
    context.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
    context.hModule = instance;
    context.lpResourceName = MAKEINTRESOURCEW(2);
    HANDLE activation = CreateActCtxW(&context);
    ULONG_PTR cookie = 0;
    const bool active = activation != INVALID_HANDLE_VALUE && ActivateActCtx(activation, &cookie);
    if (DialogBoxW(instance, MAKEINTRESOURCEW(IDD_CONFIG), parent, DlgProc) == -1) {
        MessageBoxW(parent, L"Не удалось открыть окно настроек.", L"Robocopy WCX", MB_OK | MB_ICONWARNING);
    }
    if (active) DeactivateActCtx(0, cookie);
    if (activation != INVALID_HANDLE_VALUE) ReleaseActCtx(activation);
}
