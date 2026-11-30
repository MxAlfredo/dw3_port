// Starts another process; see process_launch.h.
#include "process_launch.h"

#include "i18n.h"

#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#define _BSDTYPES_DEFINED // pc/win/compat.h (force-included) already declares u_long & co. as the game wants them; MinGW's <_bsd_types.h> would clash
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

std::string commandLineText(const std::vector<std::string> &args) {
    std::string out;
    for (const std::string &a : args) {
        if (!out.empty()) out += ' ';
        if (a.empty() || a.find_first_of(" \t\"") != std::string::npos) out += "\"" + a + "\"";
        else out += a;
    }
    return out;
}

#ifdef _WIN32

std::string currentExecutable() {
    char path[MAX_PATH * 4];
    DWORD n = GetModuleFileNameA(nullptr, path, sizeof path);
    return n > 0 && n < sizeof path ? std::string(path, n) : std::string();
}

bool openInFileManager(const std::string &path, std::string &err) {
    HINSTANCE rc = ShellExecuteA(nullptr, "open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(rc) <= 32) {
        err = trf("the file manager did not open %s", path.c_str());
        return false;
    }
    return true;
}

void reapChildren() {} // a Windows child that ended leaves nothing but a handle, which launchProcess closes

namespace {
// CreateProcess's rule for one argument (the one CommandLineToArgvW reads back): quotes around it when it has a space, a backslash run before a quote doubled.
std::string quoteArg(const std::string &a) {
    if (!a.empty() && a.find_first_of(" \t\"") == std::string::npos) return a;
    std::string out = "\"";
    size_t backslashes = 0;
    for (char c : a) {
        if (c == '\\') {
            backslashes++;
            continue;
        }
        if (c == '"') out.append(backslashes * 2 + 1, '\\');
        else out.append(backslashes, '\\');
        backslashes = 0;
        out += c;
    }
    out.append(backslashes * 2, '\\');
    return out + "\"";
}
} // namespace

bool launchProcess(const std::vector<std::string> &args, const std::vector<std::pair<std::string, std::string>> &env, bool wait, int *exitCode,
                   std::string &err, long long *handle) {
    if (handle != nullptr) *handle = 0;
    if (args.empty()) {
        err = tr("no program to start");
        return false;
    }
    for (const auto &kv : env) SetEnvironmentVariableA(kv.first.c_str(), kv.second.c_str()); // the child inherits them
    std::string line;
    for (const std::string &a : args) line += (line.empty() ? "" : " ") + quoteArg(a);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    std::memset(&si, 0, sizeof si);
    std::memset(&pi, 0, sizeof pi);
    si.cb = sizeof si;
    std::vector<char> mutableLine(line.begin(), line.end());
    mutableLine.push_back('\0');
    if (!CreateProcessA(args[0].c_str(), mutableLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        err = trf("CreateProcess failed (error %d)", static_cast<int>(GetLastError()));
        return false;
    }
    if (wait) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        if (exitCode != nullptr) *exitCode = static_cast<int>(code);
    }
    CloseHandle(pi.hThread);
    if (!wait && handle != nullptr) *handle = reinterpret_cast<long long>(pi.hProcess); // processRunning closes it once the child ended
    else CloseHandle(pi.hProcess);
    return true;
}

bool processRunning(long long handle) {
    if (handle == 0) return false;
    HANDLE h = reinterpret_cast<HANDLE>(handle);
    if (WaitForSingleObject(h, 0) == WAIT_TIMEOUT) return true;
    CloseHandle(h);
    return false;
}


ChildProcess::~ChildProcess() { stop(); }

bool ChildProcess::start(const std::vector<std::string> &args, const std::vector<std::pair<std::string, std::string>> &env, std::string &err) {
    if (args.empty()) {
        err = tr("no program to start");
        return false;
    }
    for (const auto &kv : env) SetEnvironmentVariableA(kv.first.c_str(), kv.second.c_str());
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof sa;
    sa.lpSecurityDescriptor = nullptr;
    sa.bInheritHandle = TRUE;
    HANDLE readEnd = nullptr, writeEnd = nullptr;
    if (!CreatePipe(&readEnd, &writeEnd, &sa, 0)) {
        err = trf("CreateProcess failed (error %d)", static_cast<int>(GetLastError()));
        return false;
    }
    SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0); // the child inherits only the write end
    std::string line;
    for (const std::string &a : args) line += (line.empty() ? "" : " ") + quoteArg(a);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    std::memset(&si, 0, sizeof si);
    std::memset(&pi, 0, sizeof pi);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = writeEnd;
    si.hStdError = writeEnd;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    std::vector<char> mutableLine(line.begin(), line.end());
    mutableLine.push_back('\0');
    BOOL ok = CreateProcessA(args[0].c_str(), mutableLine.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(writeEnd);
    if (!ok) {
        err = trf("CreateProcess failed (error %d)", static_cast<int>(GetLastError()));
        CloseHandle(readEnd);
        return false;
    }
    CloseHandle(pi.hThread);
    process_ = reinterpret_cast<long long>(pi.hProcess);
    pipe_ = reinterpret_cast<long long>(readEnd);
    started_ = true;
    ended_ = false;
    return true;
}

bool ChildProcess::poll(std::string &out) {
    if (!started_ || ended_) return false;
    HANDLE pipe = reinterpret_cast<HANDLE>(pipe_);
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &avail, nullptr)) break; // the write end closed: the child (and its children) ended
        if (avail == 0) break;
        char buf[4096];
        DWORD got = 0;
        if (!ReadFile(pipe, buf, sizeof buf, &got, nullptr) || got == 0) break;
        out.append(buf, got);
    }
    HANDLE proc = reinterpret_cast<HANDLE>(process_);
    if (WaitForSingleObject(proc, 0) == WAIT_OBJECT_0) {
        DWORD avail = 0;
        if (PeekNamedPipe(pipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) return true; // read the rest next frame
        DWORD code = 0;
        GetExitCodeProcess(proc, &code);
        exitCode_ = static_cast<int>(code);
        ended_ = true;
        stop();
        return false;
    }
    return true;
}

void ChildProcess::stop() {
    if (!started_) return;
    if (!ended_ && process_ != 0) TerminateProcess(reinterpret_cast<HANDLE>(process_), 1);
    if (process_ != 0) CloseHandle(reinterpret_cast<HANDLE>(process_));
    if (pipe_ != -1) CloseHandle(reinterpret_cast<HANDLE>(pipe_));
    process_ = 0;
    pipe_ = -1;
    started_ = false;
}

#else

namespace {
std::vector<pid_t> &children() {
    static std::vector<pid_t> pids;
    return pids;
}

// This process's environment with `env` (name, value) set over it, as "NAME=value" strings.
std::vector<std::string> environmentWith(const std::vector<std::pair<std::string, std::string>> &env) {
    std::vector<std::string> vars;
    for (char **e = environ; e != nullptr && *e != nullptr; e++) {
        bool replaced = false;
        for (const auto &kv : env) {
            const std::string &name = kv.first;
            if (std::strncmp(*e, name.c_str(), name.size()) == 0 && (*e)[name.size()] == '=') replaced = true;
        }
        if (!replaced) vars.push_back(*e);
    }
    for (const auto &kv : env) vars.push_back(kv.first + "=" + kv.second);
    return vars;
}
} // namespace

std::string currentExecutable() {
    char path[4096];
    ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
    if (n <= 0) return std::string();
    path[n] = '\0';
    return path;
}

void reapChildren() {
    std::vector<pid_t> &pids = children();
    for (size_t i = 0; i < pids.size();) {
        int status = 0;
        if (waitpid(pids[i], &status, WNOHANG) != 0) pids.erase(pids.begin() + static_cast<long>(i)); // ended (or not ours any more)
        else i++;
    }
}

bool openInFileManager(const std::string &path, std::string &err) {
#ifdef __APPLE__
    const char *program = "open";
#else
    const char *program = "xdg-open";
#endif
    char *argv[] = {const_cast<char *>(program), const_cast<char *>(path.c_str()), nullptr};
    pid_t pid = 0;
    int rc = posix_spawnp(&pid, program, nullptr, nullptr, argv, environ); // searches PATH, unlike launchProcess
    if (rc != 0) {
        err = trf("could not start %s: %s", program, std::strerror(rc));
        return false;
    }
    children().push_back(pid);
    return true;
}

bool launchProcess(const std::vector<std::string> &args, const std::vector<std::pair<std::string, std::string>> &env, bool wait, int *exitCode,
                   std::string &err, long long *handle) {
    if (handle != nullptr) *handle = 0;
    if (args.empty()) {
        err = tr("no program to start");
        return false;
    }
    std::vector<std::string> vars = environmentWith(env);
    std::vector<char *> envp, argv;
    for (std::string &v : vars) envp.push_back(&v[0]);
    envp.push_back(nullptr);
    for (const std::string &a : args) argv.push_back(const_cast<char *>(a.c_str()));
    argv.push_back(nullptr);

    pid_t pid = 0;
    int rc = posix_spawn(&pid, args[0].c_str(), nullptr, nullptr, argv.data(), envp.data());
    if (rc != 0) {
        err = trf("could not start %s: %s", args[0].c_str(), std::strerror(rc));
        return false;
    }
    if (wait) {
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        if (exitCode != nullptr) *exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
    } else {
        children().push_back(pid);
        if (handle != nullptr) *handle = pid;
    }
    return true;
}

bool processRunning(long long handle) {
    if (handle <= 0) return false;
    int status = 0;
    const pid_t r = waitpid(static_cast<pid_t>(handle), &status, WNOHANG);
    if (r == 0) return true; // still running
    std::vector<pid_t> &pids = children(); // it ended (or reapChildren collected it already): it is no child to reap any more
    for (size_t i = 0; i < pids.size(); i++)
        if (pids[i] == static_cast<pid_t>(handle)) {
            pids.erase(pids.begin() + static_cast<long>(i));
            break;
        }
    return false;
}

ChildProcess::~ChildProcess() { stop(); }

bool ChildProcess::start(const std::vector<std::string> &args, const std::vector<std::pair<std::string, std::string>> &env, std::string &err) {
    if (args.empty()) {
        err = tr("no program to start");
        return false;
    }
    int fds[2];
    if (pipe(fds) != 0) {
        err = trf("could not start %s: %s", args[0].c_str(), std::strerror(errno));
        return false;
    }
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL, 0) | O_NONBLOCK);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, fds[1], 1); // dup2 clears close-on-exec on the new descriptor
    posix_spawn_file_actions_adddup2(&actions, fds[1], 2);
    std::vector<std::string> vars = environmentWith(env);
    std::vector<char *> envp, argv;
    for (std::string &v : vars) envp.push_back(&v[0]);
    envp.push_back(nullptr);
    for (const std::string &a : args) argv.push_back(const_cast<char *>(a.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    int rc = posix_spawn(&pid, args[0].c_str(), &actions, nullptr, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&actions);
    close(fds[1]);
    if (rc != 0) {
        close(fds[0]);
        err = trf("could not start %s: %s", args[0].c_str(), std::strerror(rc));
        return false;
    }
    process_ = pid;
    pipe_ = fds[0];
    started_ = true;
    ended_ = false;
    return true;
}

bool ChildProcess::poll(std::string &out) {
    if (!started_ || ended_) return false;
    auto drain = [&]() {
        for (;;) {
            char buf[4096];
            ssize_t n = read(static_cast<int>(pipe_), buf, sizeof buf);
            if (n <= 0) break; // nothing more for now (EAGAIN) or every write end closed
            out.append(buf, static_cast<size_t>(n));
        }
    };
    drain();
    int status = 0;
    pid_t done = waitpid(static_cast<pid_t>(process_), &status, WNOHANG);
    if (done == 0) return true;
    drain(); // what it wrote just before it ended
    exitCode_ = done < 0 ? -1 : WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
    process_ = 0; // reaped here
    ended_ = true;
    stop();
    return false;
}

void ChildProcess::stop() {
    if (!started_) return;
    if (!ended_ && process_ != 0) {
        kill(static_cast<pid_t>(process_), SIGTERM);
        int status = 0;
        waitpid(static_cast<pid_t>(process_), &status, 0);
    }
    if (pipe_ != -1) close(static_cast<int>(pipe_));
    process_ = 0;
    pipe_ = -1;
    started_ = false;
}

#endif
