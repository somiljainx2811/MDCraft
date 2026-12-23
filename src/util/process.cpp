#include "util/process.h"

#include <cstdlib>

#if defined(__unix__) || defined(__APPLE__)
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#endif

namespace nt::util {

#if defined(__unix__) || defined(__APPLE__)

bool ExecutableExists(const std::string& program) {
    if (program.empty()) return false;
    auto is_exec = [](const std::string& path) {
        struct stat st;
        return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(path.c_str(), X_OK) == 0;
    };
    if (program.find('/') != std::string::npos) return is_exec(program);
    const char* path_env = std::getenv("PATH");
    if (!path_env) return false;
    std::string paths = path_env;
    size_t start = 0;
    while (start <= paths.size()) {
        size_t colon = paths.find(':', start);
        std::string dir = paths.substr(start, colon == std::string::npos ? std::string::npos : colon - start);
        if (!dir.empty() && is_exec(dir + "/" + program)) return true;
        if (colon == std::string::npos) break;
        start = colon + 1;
    }
    return false;
}

namespace {
std::vector<char*> ToArgv(const std::vector<std::string>& args) {
    std::vector<char*> v;
    for (const std::string& a : args) v.push_back(const_cast<char*>(a.c_str()));
    v.push_back(nullptr);
    return v;
}
}  // namespace

bool RunCapture(const std::vector<std::string>& argv, std::string* out, std::string* error, double timeout_seconds) {
    if (argv.empty()) return false;
    int pipefd[2];
    if (pipe(pipefd) != 0) {
        if (error) *error = "pipe() failed";
        return false;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        if (error) *error = "fork() failed";
        return false;
    }
    if (pid == 0) {
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[0]);
        close(pipefd[1]);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) dup2(devnull, STDERR_FILENO);
        std::vector<char*> args = ToArgv(argv);
        execvp(args[0], args.data());
        _exit(127);
    }
    close(pipefd[1]);

    std::string data;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double>(timeout_seconds);
    bool timed_out = false;
    char buf[65536];
    for (;;) {
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (left <= 0) { timed_out = true; break; }
        struct pollfd pfd{pipefd[0], POLLIN, 0};
        int r = poll(&pfd, 1, static_cast<int>(std::min<long long>(left, 200)));
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) break;
        if (r == 0) continue;
        ssize_t n = read(pipefd[0], buf, sizeof(buf));
        if (n > 0) data.append(buf, static_cast<size_t>(n));
        else break;  // EOF
    }
    close(pipefd[0]);
    if (timed_out) kill(pid, SIGKILL);
    int status = 0;
    waitpid(pid, &status, 0);
    if (timed_out) {
        if (error) *error = argv[0] + " timed out";
        return false;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        if (error) *error = WIFEXITED(status) && WEXITSTATUS(status) == 127 ? argv[0] + " is not installed"
                                                                            : argv[0] + " failed";
        return false;
    }
    if (out) *out = std::move(data);
    return true;
}

bool Spawn(const std::vector<std::string>& argv) {
    if (argv.empty()) return false;
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        pid_t pid2 = fork();          // double fork: the grandchild is adopted by init, no zombie
        if (pid2 != 0) _exit(0);
        setsid();
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) { dup2(dn, 0); dup2(dn, 1); dup2(dn, 2); }
        std::vector<char*> a = ToArgv(argv);
        execvp(a[0], a.data());
        _exit(127);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return true;
}

ChildProcess::~ChildProcess() { Stop(); }

bool ChildProcess::Start(const std::vector<std::string>& argv, std::string* error) {
    Stop();
    if (argv.empty()) return false;
    pid_t pid = fork();
    if (pid < 0) {
        if (error) *error = "fork() failed";
        return false;
    }
    if (pid == 0) {
        setsid();  // its own session, so a Ctrl+C in the terminal doesn't race with our cleanup
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
        }
        std::vector<char*> args = ToArgv(argv);
        execvp(args[0], args.data());
        _exit(127);
    }
    pid_ = pid;
    return true;
}

void ChildProcess::Stop() {
    if (pid_ <= 0) return;
    kill(static_cast<pid_t>(pid_), SIGTERM);
    for (int i = 0; i < 20; ++i) {  // up to ~1 s to exit cleanly
        int status = 0;
        pid_t r = waitpid(static_cast<pid_t>(pid_), &status, WNOHANG);
        if (r != 0) { pid_ = -1; return; }
        usleep(50 * 1000);
    }
    kill(static_cast<pid_t>(pid_), SIGKILL);
    waitpid(static_cast<pid_t>(pid_), nullptr, 0);
    pid_ = -1;
}

bool ChildProcess::Alive() {
    if (pid_ <= 0) return false;
    int status = 0;
    pid_t r = waitpid(static_cast<pid_t>(pid_), &status, WNOHANG);
    if (r == 0) return true;
    pid_ = -1;
    return false;
}

#else  // unsupported platform

bool ExecutableExists(const std::string&) { return false; }
bool RunCapture(const std::vector<std::string>&, std::string*, std::string* error, double) {
    if (error) *error = "running helper programs is not supported on this platform";
    return false;
}
bool Spawn(const std::vector<std::string>&) { return false; }
ChildProcess::~ChildProcess() = default;
bool ChildProcess::Start(const std::vector<std::string>&, std::string* error) {
    if (error) *error = "not supported on this platform";
    return false;
}
void ChildProcess::Stop() {}
bool ChildProcess::Alive() { return false; }

#endif

}  // namespace nt::util
