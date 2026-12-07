#pragma once

#include "util.h"

enum class Profile { Sequential = 0, Balanced = 1, Fast = 2, Max = 3, Custom = 4 };
enum class Conflict { Skip = 0, Overwrite = 1, Default = 2 };

struct Settings {
    Profile profile = Profile::Balanced;
    int threads = 8;
    bool unbuffered = false;
    Conflict conflict = Conflict::Skip;
    int retries = 2;
    int waitSec = 1;
    bool restartable = false;
    bool dataOnly = false;
    bool detailLog = false;
};

Settings DefaultSettings();
int ProfileThreads(Profile profile);
const wchar_t* ProfileKey(Profile profile);
const wchar_t* ProfileLabel(Profile profile);
const wchar_t* ConflictKey(Conflict conflict);
const wchar_t* ConflictLabel(Conflict conflict);
Profile ParseProfile(const std::wstring& key);
Conflict ParseConflict(const std::wstring& key);

void SetDllInstance(HINSTANCE instance);
HINSTANCE DllInstance();
void SetDefaultIniNameAnsi(const char* iniName);
void SetIniOverride(const std::wstring& iniPath);
std::wstring IniDirectory();
std::wstring IniPath();
std::wstring LogDirectory();
std::wstring DefaultOpLogPath();

Settings LoadSettings();
Settings LoadSettingsFrom(const std::wstring& iniPath);
bool SaveSettings(const Settings& settings);
bool SaveSettingsTo(const std::wstring& iniPath, const Settings& settings);
std::wstring ResolveRobocopy();
