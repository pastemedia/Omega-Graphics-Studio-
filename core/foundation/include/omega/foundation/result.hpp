// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <utility>
#include <variant>

namespace omega {

enum class ErrorCode {
    InvalidArgument,
    NotFound,
    CycleDetected,
    StaleRevision,
    Locked,
    IoError,
    ParseError,
    SecurityViolation,
    IntegrityError,
    ResourceLimit,
    Cancelled,
    WorkerFailure,
    Unsupported,
};

struct Error {
    ErrorCode code = ErrorCode::InvalidArgument;
    std::string message;
};

template <typename T>
class Result {
public:
    Result(T value) : data_(std::move(value)) {}
    Result(Error error) : data_(std::move(error)) {}

    [[nodiscard]] bool ok() const noexcept { return std::holds_alternative<T>(data_); }
    explicit operator bool() const noexcept { return ok(); }

    T& value() & { return std::get<T>(data_); }
    const T& value() const& { return std::get<T>(data_); }
    T&& value() && { return std::get<T>(std::move(data_)); }

    const Error& error() const& { return std::get<Error>(data_); }
    Error&& error() && { return std::get<Error>(std::move(data_)); }

private:
    std::variant<T, Error> data_;
};

template <>
class Result<void> {
public:
    Result() : ok_(true) {}
    Result(Error error) : ok_(false), error_(std::move(error)) {}

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    explicit operator bool() const noexcept { return ok_; }

    const Error& error() const& { return error_; }

private:
    bool ok_ = false;
    Error error_{};
};

} // namespace omega
