#pragma once

#include "util.h"

#include <functional>

struct LogHit {
    std::wstring path;
    unsigned long long bytes = 0;
};

bool ParseDataLine(const std::wstring& line, LogHit& hit);

struct CopyRequest {
    const wchar_t* packedFile = nullptr;
    const wchar_t* subPath = nullptr;
    const wchar_t* srcPath = nullptr;
    const wchar_t* addList = nullptr;
    int flags = 0;
    std::function<bool(const wchar_t* name, int size)> progress;
};

int RunCopy(const CopyRequest& request);
