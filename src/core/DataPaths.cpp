#include "DataPaths.h"

#include <filesystem>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#endif

namespace core::paths {

namespace fs = std::filesystem;

std::string installedDataDir()
{
#ifdef _WIN32
    // The Windows folder has the program at its top, the data beside it in
    // share\orbis-reframe.
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0)
            return {};
        if (n < buf.size()) {
            buf.resize(n);
            break;
        }
        buf.resize(buf.size() * 2);
    }
    return (fs::path(buf).parent_path() / "share" / "orbis-reframe").string();
#else
    std::error_code ec;
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    if (ec || exe.empty())
        return {};
    return (exe.parent_path().parent_path() / "share" / "orbis-reframe").string();
#endif
}

std::string modelDir(const std::string &name)
{
    std::error_code ec;
    const std::string data = installedDataDir();
    const fs::path installed = data.empty() ? fs::path() : fs::path(data) / "models" / name;
    if (!installed.empty() && fs::is_directory(installed, ec))
        return installed.string();
#ifdef ORBIS_SOURCE_MODELS_DIR
    const fs::path source = fs::path(ORBIS_SOURCE_MODELS_DIR) / name;
    if (fs::is_directory(source, ec))
        return source.string();
#endif
    return installed.string();
}

bool modelFileUsable(const std::string &path)
{
    std::error_code ec;
    if (!fs::is_regular_file(path, ec))
        return false;
    const std::uintmax_t bytes = fs::file_size(path, ec);
    return !ec && bytes > 0;
}

std::string lutsDir()
{
    std::error_code ec;
    const std::string data = installedDataDir();
    const fs::path installed = data.empty() ? fs::path() : fs::path(data) / "luts";
    if (!installed.empty() && fs::is_directory(installed, ec))
        return installed.string();
#ifdef ORBIS_SOURCE_LUTS_DIR
    if (fs::is_directory(ORBIS_SOURCE_LUTS_DIR, ec))
        return ORBIS_SOURCE_LUTS_DIR;
#endif
    return installed.string();
}

} // namespace core::paths
