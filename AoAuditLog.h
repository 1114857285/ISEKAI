#pragma once

#include <Windows.h>
#include <cstdarg>
#include <cstdio>
#include <mutex>

// Narrow opt-in evidence sink for AO traces only. Normal rendering settings and
// process stdout are untouched. The harness owns and validates the evidence
// directory; this sink never creates a directory or overwrites an existing file.
class AoAuditLogSink {
public:
    AoAuditLogSink() {
        wchar_t path[8192] = {};
        const DWORD length = GetEnvironmentVariableW(L"DX12_RENDER_AUDIT_AO_LOG_PATH", path, _countof(path));
        if (length == 0) return;
        mEnabled = true;
        if (length >= _countof(path) || length < 4 ||
            !((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z')) ||
            path[1] != L':' || (path[2] != L'\\' && path[2] != L'/')) {
            Fail("invalid_absolute_path", ERROR_INVALID_NAME);
            return;
        }
        mFile = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (mFile == INVALID_HANDLE_VALUE) {
            Fail("fresh_create_failed", GetLastError());
            return;
        }
        static const char ready[] = "[AO.AuditLog] enabled=1 ready=1 schema=1\n";
        WriteLine(ready, sizeof(ready) - 1);
    }
    ~AoAuditLogSink() {
        if (mFile != INVALID_HANDLE_VALUE) {
            // WriteFile makes completed lines available to live readers; do not
            // force a disk fence three times per frame. Flush once on shutdown.
            if (!FlushFileBuffers(mFile)) Fail("final_flush_failed", GetLastError());
            if (mFile != INVALID_HANDLE_VALUE) CloseHandle(mFile);
        }
    }
    AoAuditLogSink(const AoAuditLogSink&) = delete;
    AoAuditLogSink& operator=(const AoAuditLogSink&) = delete;

    bool Enabled() const { return mEnabled; }
    int Print(const char* format, va_list args) {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mFailed || mFile == INVALID_HANDLE_VALUE) return -1;
        char line[4096] = {};
        const int length = std::vsnprintf(line, sizeof(line), format, args);
        if (length <= 0 || length >= static_cast<int>(sizeof(line)) ||
            line[length - 1] != '\n') {
            Fail("line_contract_failed", ERROR_BUFFER_OVERFLOW);
            return -1;
        }
        return WriteLine(line, static_cast<DWORD>(length)) ? length : -1;
    }
private:
    bool WriteLine(const char* data, DWORD length) {
        DWORD offset = 0;
        while (offset < length) {
            DWORD written = 0;
            if (!WriteFile(mFile, data + offset, length - offset, &written, nullptr) || written == 0) {
                Fail("line_write_failed", GetLastError());
                return false;
            }
            offset += written;
        }
        return true;
    }
    void Fail(const char* reason, DWORD error) {
        if (!mFailed) std::fprintf(stderr, "[AO.AuditLog] enabled=1 ready=0 reason=%s error=%lu\n",
            reason, static_cast<unsigned long>(error));
        mFailed = true;
        if (mFile != INVALID_HANDLE_VALUE) {
            CloseHandle(mFile);
            mFile = INVALID_HANDLE_VALUE;
        }
    }
    HANDLE mFile = INVALID_HANDLE_VALUE;
    bool mEnabled = false;
    bool mFailed = false;
    std::mutex mMutex;
};

inline int AoAuditPrintf(const char* format, ...) {
    static AoAuditLogSink sink;
    va_list args;
    va_start(args, format);
    const int result = sink.Enabled() ? sink.Print(format, args) : std::vprintf(format, args);
    va_end(args);
    return result;
}
