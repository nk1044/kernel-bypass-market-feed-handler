#include "common/cpu_utils.h"
#include "common/clock.h"

#include <fstream>
#include <ostream>
#include <thread>

#include <sys/utsname.h>

#if defined(__linux__)
#include <pthread.h>
#include <sched.h>
#endif

#ifndef GIT_COMMIT
#define GIT_COMMIT "unknown"
#endif

bool pinThreadToCore(int core) {
#if defined(__linux__)
    if (core < 0) {
        return false;
    }

    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(static_cast<std::size_t>(core), &set);

    return pthread_setaffinity_np(pthread_self(), sizeof(set), &set) == 0;
#else
    (void)core;
    return false;
#endif
}

std::string isolatedCores() {
    std::ifstream file("/sys/devices/system/cpu/isolated");
    std::string line;

    if (file) {
        std::getline(file, line);
    }

    return line;
}

void printRunInfo(std::ostream& out) {
    utsname info {};
    uname(&info);

#if defined(NDEBUG)
    const char* build = "release";
#else
    const char* build = "debug";
#endif

    std::string isolated = isolatedCores();

    out << "os:          " << info.sysname << ' ' << info.release << '\n'
        << "arch:        " << info.machine << '\n'
        << "cpus:        " << std::thread::hardware_concurrency() << '\n'
        << "isolated:    " << (isolated.empty() ? "none" : isolated) << '\n'
        << "compiler:    " << __VERSION__ << '\n'
        << "build:       " << build << '\n'
        << "git commit:  " << GIT_COMMIT << '\n'
        << "counter MHz: " << counterTicksPerSecond() / 1e6 << '\n';
}
