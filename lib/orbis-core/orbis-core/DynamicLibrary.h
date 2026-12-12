// SPDX-License-Identifier: MIT OR Apache-2.0
#pragma once

// A shared library loaded at run time -- dlopen() on Linux, LoadLibrary() on
// Windows -- for the libraries the program uses only when they're there
// (ONNX Runtime, the NVIDIA encoder's driver library).

#include <string>

namespace orbiscore {

class DynamicLibrary {
public:
    DynamicLibrary() = default;
    // Loads `name`: a file name the system's loader searches for, or a path.
    explicit DynamicLibrary(const std::string &name);
    ~DynamicLibrary();
    DynamicLibrary(DynamicLibrary &&other) noexcept;
    DynamicLibrary &operator=(DynamicLibrary &&other) noexcept;
    DynamicLibrary(const DynamicLibrary &) = delete;
    DynamicLibrary &operator=(const DynamicLibrary &) = delete;

    bool loaded() const { return m_handle != nullptr; }
    // Why the load failed, in the system's words; empty once loaded.
    const std::string &error() const { return m_error; }
    // The exported symbol `name`, or null.
    void *symbol(const char *name) const;
    // Keeps the library loaded for the rest of the process: for an API whose
    // function table is used after the loader returns.
    void leak() { m_handle = nullptr; }

private:
    void *m_handle = nullptr;
    std::string m_error;
};

} // namespace orbiscore
