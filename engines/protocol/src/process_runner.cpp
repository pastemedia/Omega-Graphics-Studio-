// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/workers/process_runner.hpp"

#include <cstdlib>
#include <filesystem>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace omega::workers {

std::string find_executable_on_path(const std::string& name) {
    const char* path_env = std::getenv("PATH");
    if (!path_env) {
        return {};
    }
#ifdef _WIN32
    const char sep = ';';
#else
    const char sep = ':';
#endif
    std::istringstream iss(path_env);
    std::string dir;
    while (std::getline(iss, dir, sep)) {
        if (dir.empty()) continue;
        const std::filesystem::path candidate = std::filesystem::path(dir) / name;
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec) && std::filesystem::is_regular_file(candidate, ec)) {
            return candidate.string();
        }
#ifdef _WIN32
        const std::filesystem::path candidate_exe = std::filesystem::path(dir) / (name + ".exe");
        if (std::filesystem::exists(candidate_exe, ec) &&
            std::filesystem::is_regular_file(candidate_exe, ec)) {
            return candidate_exe.string();
        }
#endif
    }
    return {};
}

#ifdef _WIN32
Result<ProcessOutput> run_process_args(const std::string& executable,
                                       const std::vector<std::string>& args, int timeout_ms) {
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE out_read = nullptr, out_write = nullptr;
    if (!CreatePipe(&out_read, &out_write, &sa, 0)) {
        return Error{ErrorCode::WorkerFailure, "CreatePipe failed"};
    }
    SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);

    // Quote arguments safely for Win32 command line (no shell involved).
    auto quote_arg = [](const std::string& a) {
        std::string q = "\"";
        for (char c : a) {
            if (c == '"') q += "\\\"";
            else q += c;
        }
        q += "\"";
        return q;
    };
    std::string cmdline = quote_arg(executable);
    for (const auto& a : args) {
        cmdline += " " + quote_arg(a);
    }

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = out_write;
    si.hStdError = out_write;
    PROCESS_INFORMATION pi{};

    HANDLE job = CreateJobObjectA(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
    }

    if (!CreateProcessA(executable.c_str(), cmdline.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) {
        CloseHandle(out_read);
        CloseHandle(out_write);
        if (job) CloseHandle(job);
        return Error{ErrorCode::WorkerFailure, "CreateProcessA failed for: " + executable};
    }
    if (job) {
        AssignProcessToJobObject(job, pi.hProcess);
    }
    ResumeThread(pi.hThread);
    CloseHandle(out_write);

    ProcessOutput result;
    char buf[4096];
    DWORD read_bytes = 0;
    while (ReadFile(out_read, buf, sizeof(buf), &read_bytes, nullptr) && read_bytes > 0) {
        result.stdout_text.append(buf, read_bytes);
    }
    CloseHandle(out_read);

    WaitForSingleObject(pi.hProcess, static_cast<DWORD>(timeout_ms));
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    result.exit_code = static_cast<int>(code);

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (job) CloseHandle(job);
    return result;
}
#else
Result<ProcessOutput> run_process_args(const std::string& executable,
                                       const std::vector<std::string>& args, int) {
    int out_pipe[2]{-1, -1};
    if (::pipe(out_pipe) != 0) {
        return Error{ErrorCode::WorkerFailure, "pipe() failed"};
    }
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        return Error{ErrorCode::WorkerFailure, "fork() failed"};
    }
    if (pid == 0) {
        ::close(out_pipe[0]);
        ::dup2(out_pipe[1], STDOUT_FILENO);
        ::dup2(out_pipe[1], STDERR_FILENO);
        ::close(out_pipe[1]);

        std::vector<char*> argv;
        argv.reserve(args.size() + 2);
        argv.push_back(const_cast<char*>(executable.c_str()));
        for (const auto& a : args) {
            argv.push_back(const_cast<char*>(a.c_str()));
        }
        argv.push_back(nullptr);
        ::execv(executable.c_str(), argv.data());
        _exit(127);
    }

    ::close(out_pipe[1]);
    ProcessOutput result;
    char buf[4096];
    ssize_t n = 0;
    while ((n = ::read(out_pipe[0], buf, sizeof(buf))) > 0) {
        result.stdout_text.append(buf, static_cast<std::size_t>(n));
    }
    ::close(out_pipe[0]);

    int status = 0;
    ::waitpid(pid, &status, 0);
    if (WIFEXITED(status)) {
        result.exit_code = WEXITSTATUS(status);
    } else {
        result.exit_code = -1;
    }
    return result;
}
#endif

} // namespace omega::workers
