#include "Public/Core/NFC_Logging.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <deque>
#include <share.h>
#include <mutex>

const FNFC_LogCategory LogNitroFan{"LogNitroFan"};
const FNFC_LogCategory LogPawnIO{"LogPawnIO"};
const FNFC_LogCategory LogEmbeddedController{"LogEmbeddedController"};
const FNFC_LogCategory LogSensors{"LogSensors"};
const FNFC_LogCategory LogFanControl{"LogFanControl"};
const FNFC_LogCategory LogSettings{"LogSettings"};
const FNFC_LogCategory LogUserInterface{"LogUserInterface"};
const FNFC_LogCategory LogInput{"LogInput"};

namespace {
    /** Upper bound of lines kept in memory for the UI; older lines only live in the file. */
    constexpr size_t MaxRetainedLines = 400;

    std::mutex LogMutex;
    FILE* LogFile = nullptr;
    std::deque<FNFC_LogLine> RecentLines;
}

void FNFC_Logger::Initialize(const std::wstring& LogFilePath) {
    std::lock_guard Lock(LogMutex);
    if (LogFile) {
        return;
    }
    // Deny writers only, so the log can be read (Notepad, tail) while the app runs.
    LogFile = _wfsopen(LogFilePath.c_str(), L"w, ccs=UTF-8", _SH_DENYWR);
}

void FNFC_Logger::Shutdown() {
    std::lock_guard Lock(LogMutex);
    if (LogFile) {
        fclose(LogFile);
        LogFile = nullptr;
    }
}

void FNFC_Logger::Write(const FNFC_LogCategory& Category, ENFC_LogVerbosity Verbosity, const char* Format, ...) {
    char Message[1024];
    va_list Args;
    va_start(Args, Format);
    vsnprintf(Message, sizeof(Message), Format, Args);
    va_end(Args);

    SYSTEMTIME Time;
    GetLocalTime(&Time);

    const char* VerbosityName = "";
    switch (Verbosity) {
        case ENFC_LogVerbosity::Log:     VerbosityName = "";          break;
        case ENFC_LogVerbosity::Warning: VerbosityName = "Warning: "; break;
        case ENFC_LogVerbosity::Error:   VerbosityName = "Error: ";   break;
    }

    char Line[1200];
    snprintf(Line, sizeof(Line), "[%02u:%02u:%02u] %s: %s%s",
             Time.wHour, Time.wMinute, Time.wSecond, Category.Name, VerbosityName, Message);

    std::lock_guard Lock(LogMutex);
    OutputDebugStringA(Line);
    OutputDebugStringA("\n");
    if (LogFile) {
        // The file is opened in UTF-8 text mode, so write through the wide API.
        wchar_t WideLine[1200];
        MultiByteToWideChar(CP_UTF8, 0, Line, -1, WideLine, 1200);
        fwprintf(LogFile, L"%s\n", WideLine);
        fflush(LogFile);
    }
    RecentLines.push_back({Verbosity, Line});
    if (RecentLines.size() > MaxRetainedLines) {
        RecentLines.pop_front();
    }
}

void FNFC_Logger::GetRecentLines(std::vector<FNFC_LogLine>& OutLines, size_t MaxLines) {
    std::lock_guard Lock(LogMutex);
    OutLines.clear();
    const size_t Count = RecentLines.size() < MaxLines ? RecentLines.size() : MaxLines;
    OutLines.assign(RecentLines.end() - static_cast<std::ptrdiff_t>(Count), RecentLines.end());
}
