#pragma once

#include <sstream>
#include <string>

namespace dos {

enum class LogLevel { kDebug = 0, kInfo, kWarn, kError };

void SetLogLevel(LogLevel level);
LogLevel GetLogLevel();
void LogLine(LogLevel level, const std::string& message);

// Builds one log line and writes it atomically when destroyed.
class LogStream {
public:
    explicit LogStream(LogLevel level) : level_(level) {}
    ~LogStream() { LogLine(level_, stream_.str()); }

    template <typename T>
    LogStream& operator<<(const T& value) {
        stream_ << value;
        return *this;
    }

private:
    LogLevel level_;
    std::ostringstream stream_;
};

}  // namespace dos

#define DOS_LOG(level) \
    if (::dos::LogLevel::level >= ::dos::GetLogLevel()) ::dos::LogStream(::dos::LogLevel::level)
