// process.h - launching helper programs (the clipboard tools wl-paste / xclip)
// WITHOUT a shell: arguments are
// passed as an array, so text from the user or the model can never be
// interpreted as a command. Linux/macOS only; on other platforms every
// call reports "unsupported" and the features that need it are
// disabled with a message.

#ifndef NOTES_UTIL_PROCESS_H
#define NOTES_UTIL_PROCESS_H

#include <string>
#include <vector>

namespace nt::util {

// True if `program` (a bare name searched on PATH, or a path) is an executable file.
bool ExecutableExists(const std::string& program);

// Runs argv to completion, capturing stdout. Returns false if it couldn't
// be started, timed out (the process is killed), or exited non-zero.
bool RunCapture(const std::vector<std::string>& argv, std::string* out, std::string* error, double timeout_seconds);

// Starts argv and does not wait for it (opening a link with xdg-open). Returns false when it cannot start.
bool Spawn(const std::vector<std::string>& argv);

// A long-running child (the voice server), stopped when this object is
// destroyed.
class ChildProcess {
public:
    ChildProcess() = default;
    ~ChildProcess();
    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;

    bool Start(const std::vector<std::string>& argv, std::string* error);
    void Stop();
    bool Alive();  // false once it has exited

private:
    long pid_ = -1;
};

}  // namespace nt::util

#endif  // NOTES_UTIL_PROCESS_H
