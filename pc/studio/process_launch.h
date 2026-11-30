// Starts another process (the Studio's Test button runs the game in one). Linux and macOS use posix_spawn, Windows CreateProcess.
#ifndef DW3_STUDIO_PROCESS_LAUNCH_H
#define DW3_STUDIO_PROCESS_LAUNCH_H

#include <string>
#include <utility>
#include <vector>

// The path of the running executable (the Studio is a window of the game's own executable); empty when the system does not say.
std::string currentExecutable();

// Starts args[0] with the arguments args[1..] and the environment of this process plus `env` (name, value). With wait false the child
// runs on its own and the call returns at once (it is reaped later: see reapChildren); with wait true the call returns when it exits and
// *exitCode is its exit code. False and a reason in err when the process could not be started.
bool launchProcess(const std::vector<std::string> &args, const std::vector<std::pair<std::string, std::string>> &env, bool wait, int *exitCode,
                   std::string &err, long long *handle = nullptr);

// With wait false and `handle` given, launchProcess sets *handle to the child (a pid on POSIX, a process HANDLE on Windows). True while that child
// still runs; false once it ended (or for 0). A child that ended is collected here, so call it until it says false, then forget the handle.
bool processRunning(long long handle);

// Shows a folder in the system's file manager (xdg-open on Linux, ShellExecute on Windows, open on macOS); it does not wait for it. False and a reason in err.
bool openInFileManager(const std::string &path, std::string &err);

// Collects the children that already ended (no zombies are left behind). Call it once in a while; it never blocks.
void reapChildren();

// A child process whose output (stdout and stderr together) the caller reads while the window keeps drawing: start it, call poll once a frame.
class ChildProcess {
public:
    ChildProcess() = default;
    ChildProcess(const ChildProcess &) = delete;
    ChildProcess &operator=(const ChildProcess &) = delete;
    ~ChildProcess(); // stops a child that still runs

    // Starts args[0] with the environment of this process plus `env`. False and a reason in err when it could not be started.
    bool start(const std::vector<std::string> &args, const std::vector<std::pair<std::string, std::string>> &env, std::string &err);
    // Appends what the child wrote since the last call to `out`. Never blocks. True while the child runs or output is still unread; false once it
    // ended and everything was read (exitCode() is then its code). False too when it was never started.
    bool poll(std::string &out);
    // Stops the child (and drops what it wrote): it is not running afterwards.
    void cancel() { stop(); ended_ = true; }
    bool running() const { return started_ && !ended_; }
    int exitCode() const { return exitCode_; }

private:
    void stop();
    bool started_ = false, ended_ = false;
    int exitCode_ = -1;
    long long process_ = 0; // pid (POSIX) or process HANDLE (Windows)
    long long pipe_ = -1;   // read end: file descriptor (POSIX) or HANDLE (Windows)
};

// The command line as a person would type it (arguments with spaces in quotes), for a log line.
std::string commandLineText(const std::vector<std::string> &args);

#endif
