#pragma once
#if defined(_WIN32)

#include <csignal>
#include <filesystem>
#include <string>
#include <vector>

#include <io.h>
#include <process.h>

typedef int pid_t;
#if !defined(_SSIZE_T_DEFINED) && !defined(__MINGW32__)
typedef long long ssize_t;
#define _SSIZE_T_DEFINED
#endif

#ifndef WNOHANG
#define WNOHANG 1
#endif
#ifndef WIFEXITED
#define WIFEXITED(status) (true)
#define WEXITSTATUS(status) (status)
#endif
#ifndef SIGTERM
#define SIGTERM 15
#endif

pid_t hdrspaceSpawnShell(const std::string& command, const std::filesystem::path& logPath);

pid_t waitpid(pid_t pid, int* status, int options);

int kill(pid_t pid, int signal);

std::filesystem::path hdrspaceExecutablePathWin();

std::vector<std::filesystem::path> hdrspaceWildcardPaths(const std::filesystem::path& pattern);

std::filesystem::path hdrspaceLocalAppData();

#endif
