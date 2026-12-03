#pragma once

#include "config.h"

struct OpLogInfo {
    std::wstring source;
    std::wstring destination;
    Settings settings;
    int files = 0;
    int errors = 0;
    unsigned long long elapsedMs = 0;
    bool hasRobocopyCode = false;
    unsigned robocopyCode = 0;
    int pluginCode = 0;
    const wchar_t* note = nullptr;
};

std::wstring DescribeRobocopyCode(unsigned code);
bool WriteOpLog(const OpLogInfo& info);
