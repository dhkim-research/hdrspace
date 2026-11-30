#ifndef MERGEHDR_DESKTOP_PLATFORM_PROCESSRUNNER_H
#define MERGEHDR_DESKTOP_PLATFORM_PROCESSRUNNER_H

#include <chrono>
#include <cstddef>
#include <mutex>
#include <string>

#if defined(_WIN32)
#include "platform/WinPosix.h"
#else
#include <sys/types.h>
#endif

struct ProcessResult {
    int exitCode = -1;
    std::string stdoutText;
    std::string stderrText;
};

ProcessResult runShellCommandWithCapturedOutput(const std::string &command);

void registerChildProcess(pid_t pid, bool processGroup);
pid_t waitChildProcess(pid_t pid, int *status, int options);
std::size_t childProcessCount();

std::size_t terminateChildProcesses(std::chrono::milliseconds grace);

void stopChildProcess(pid_t pid, bool processGroup, std::chrono::milliseconds grace);

#if !defined(_WIN32)
std::mutex &childSpawnMutex();

void resetSignalsInChild();
#endif

#endif
