#pragma once

#include <iosfwd>
#include <string>

// Pins the calling thread to one CPU core, so the scheduler never moves it.
// Returns false if it failed or is not supported (pinning is Linux-only;
// on macOS this does nothing and returns false).
bool pinThreadToCore(int core);

// The isolated core list from /sys/devices/system/cpu/isolated, e.g. "2-3".
// Empty string when there are none or the file does not exist.
std::string isolatedCores();

// Prints machine and build details that must be saved with every result:
// OS/kernel, CPU architecture, compiler, build type and git commit.
void printRunInfo(std::ostream& out);
