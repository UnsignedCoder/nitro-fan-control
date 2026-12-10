#pragma once

#include <cstdint>
#include <string>
#include <vector>

/**
 * Severity of a log line.
 *
 * Mirrors the Log/Warning/Error split used across the project: Error is for
 * programmer-error or invalid hardware state, Warning for expected-but-notable
 * runtime conditions (sensor hiccup, EC re-locked after resume), Log for the rest.
 */
enum class ENFC_LogVerbosity : uint8_t {
    Log,
    Warning,
    Error
};

/**
 * A named log category, e.g. LogEmbeddedController.
 *
 * Categories exist so the log file and the in-app log panel can be filtered by
 * subsystem. Declare new ones here and define them in NFC_Logging.cpp rather than
 * reusing LogNitroFan for subsystem-specific output.
 *
 * @see NFC_LOG
 */
struct FNFC_LogCategory {
    /** Display name written in front of every line from this category. */
    const char* Name;
};

extern const FNFC_LogCategory LogNitroFan;
extern const FNFC_LogCategory LogPawnIO;
extern const FNFC_LogCategory LogEmbeddedController;
extern const FNFC_LogCategory LogSensors;
extern const FNFC_LogCategory LogFanControl;
extern const FNFC_LogCategory LogSettings;
extern const FNFC_LogCategory LogUserInterface;
extern const FNFC_LogCategory LogInput;

/** One captured log line, kept in memory for the in-app log panel. */
struct FNFC_LogLine {
    /** Severity the line was logged at. */
    ENFC_LogVerbosity Verbosity = ENFC_LogVerbosity::Log;

    /** Fully formatted text, including timestamp and category. */
    std::string Text;
};

/**
 * Process-wide log sink: writes to a log file next to the settings, to the
 * debugger output, and to a bounded in-memory ring for the UI.
 *
 * Thread-safe; the fan control thread and the UI thread both log through it.
 *
 * @note Initialize() must be called once before the first NFC_LOG, otherwise lines
 *       only reach the debugger output and the in-memory ring.
 * @see NFC_LOG
 */
class FNFC_Logger {
public:
    /**
     * Opens (and truncates) the log file.
     * @param LogFilePath Absolute path of the log file to write.
     */
    static void Initialize(const std::wstring& LogFilePath);

    /** Flushes and closes the log file. Safe to call more than once. */
    static void Shutdown();

    /**
     * Formats and records one line. Use the NFC_LOG macro instead of calling this.
     * @param Category  Subsystem the line belongs to.
     * @param Verbosity Severity of the line.
     * @param Format    printf-style format string.
     */
    static void Write(const FNFC_LogCategory& Category, ENFC_LogVerbosity Verbosity, const char* Format, ...);

    /**
     * Copies the most recent lines for display.
     * @param OutLines Receives up to MaxLines most recent lines, oldest first.
     * @param MaxLines Upper bound on lines returned.
     */
    static void GetRecentLines(std::vector<FNFC_LogLine>& OutLines, size_t MaxLines);
};

/** Logs a printf-style line under a category, e.g. NFC_LOG(LogSensors, Warning, "x=%d", X). */
#define NFC_LOG(Category, Verbosity, Format, ...) \
    FNFC_Logger::Write(Category, ENFC_LogVerbosity::Verbosity, Format, ##__VA_ARGS__)
