#pragma once

#include <optional>
#include <string>
#include <utility>

namespace dos {

enum class Code {
    kOk,
    kNotFound,
    kCorruption,
    kIOError,
    kInvalidArgument,
    kUnavailable,
    kResourceExhausted,
};

const char* CodeName(Code code);

// Error type used across the engine. Functions that can fail return Status or Result<T>.
class Status {
public:
    Status() = default;
    Status(Code code, std::string message) : code_(code), message_(std::move(message)) {}

    static Status Ok() { return {}; }
    static Status NotFound(std::string m) { return {Code::kNotFound, std::move(m)}; }
    static Status Corruption(std::string m) { return {Code::kCorruption, std::move(m)}; }
    static Status IOError(std::string m) { return {Code::kIOError, std::move(m)}; }
    static Status InvalidArgument(std::string m) { return {Code::kInvalidArgument, std::move(m)}; }
    static Status Unavailable(std::string m) { return {Code::kUnavailable, std::move(m)}; }
    static Status ResourceExhausted(std::string m) {
        return {Code::kResourceExhausted, std::move(m)};
    }

    bool ok() const { return code_ == Code::kOk; }
    Code code() const { return code_; }
    const std::string& message() const { return message_; }
    std::string ToString() const {
        return ok() ? "OK" : std::string(CodeName(code_)) + ": " + message_;
    }

private:
    Code code_ = Code::kOk;
    std::string message_;
};

// Either a value or the Status explaining why there is none.
template <typename T>
class Result {
public:
    Result(T value) : value_(std::move(value)) {}
    Result(Status status) : status_(std::move(status)) {}

    bool ok() const { return value_.has_value(); }
    const Status& status() const { return status_; }
    T& value() { return *value_; }
    const T& value() const { return *value_; }

private:
    Status status_;
    std::optional<T> value_;
};

}  // namespace dos
