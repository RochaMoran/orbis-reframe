// SPDX-License-Identifier: MIT OR Apache-2.0
#include <orbis-core/DynamicLibrary.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <utility>

namespace orbiscore {

#ifdef _WIN32
namespace {
std::string lastError()
{
    const DWORD code = GetLastError();
    char *text = nullptr;
    FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                       FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, code, 0, reinterpret_cast<char *>(&text), 0, nullptr);
    std::string s = text ? text : "error " + std::to_string(code);
    LocalFree(text);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' '))
        s.pop_back();
    return s;
}
} // namespace
#endif

DynamicLibrary::DynamicLibrary(const std::string &name)
{
#ifdef _WIN32
    // UTF-8 in, as every path in the program; LoadLibraryW takes UTF-16.
    const int n = MultiByteToWideChar(CP_UTF8, 0, name.c_str(), -1, nullptr, 0);
    std::wstring wide(n > 0 ? n - 1 : 0, L'\0');
    if (n > 0)
        MultiByteToWideChar(CP_UTF8, 0, name.c_str(), -1, wide.data(), n);
    m_handle = LoadLibraryW(wide.c_str());
    if (!m_handle)
        m_error = name + ": " + lastError();
#else
    m_handle = dlopen(name.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!m_handle) {
        const char *e = dlerror();
        m_error = e ? e : name + ": can't be loaded";
    }
#endif
}

DynamicLibrary::~DynamicLibrary()
{
    if (!m_handle)
        return;
#ifdef _WIN32
    FreeLibrary(static_cast<HMODULE>(m_handle));
#else
    dlclose(m_handle);
#endif
}

DynamicLibrary::DynamicLibrary(DynamicLibrary &&other) noexcept
    : m_handle(std::exchange(other.m_handle, nullptr))
    , m_error(std::move(other.m_error))
{
}

DynamicLibrary &DynamicLibrary::operator=(DynamicLibrary &&other) noexcept
{
    if (this != &other) {
        DynamicLibrary gone(std::move(*this));
        m_handle = std::exchange(other.m_handle, nullptr);
        m_error = std::move(other.m_error);
    }
    return *this;
}

void *DynamicLibrary::symbol(const char *name) const
{
    if (!m_handle)
        return nullptr;
#ifdef _WIN32
    return reinterpret_cast<void *>(GetProcAddress(static_cast<HMODULE>(m_handle), name));
#else
    return dlsym(m_handle, name);
#endif
}

} // namespace orbiscore
