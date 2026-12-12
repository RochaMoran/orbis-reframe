// SPDX-License-Identifier: MIT OR Apache-2.0
#pragma once

// Setting and removing an environment variable of this process, for the
// tests and tools that switch a path on for a run (ORBIS_NO_GPU_STITCH, ...).
// POSIX's setenv / unsetenv; Windows has _putenv_s, where an empty value
// removes the variable -- so there a variable can't be set to "".

#include <cstdlib>

namespace orbiscore::env {

inline void set(const char *name, const char *value)
{
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

inline void unset(const char *name)
{
#ifdef _WIN32
    _putenv_s(name, "");
#else
    unsetenv(name);
#endif
}

} // namespace orbiscore::env
