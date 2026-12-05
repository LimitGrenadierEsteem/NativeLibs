#include "monitor_settings.h"
#include "monitor_ini_io.h"
#include "sunward/sdk/configuration.h"

namespace sunward::performance_monitor {
namespace {

constexpr char defaults[] =
    "; Sunward Performance Monitor 0.3.0 configuration.\r\n"
    "; Created beside SunwardPerformanceMonitor.asi after successful startup.\r\n"
    "; Edit this file, then restart the game. Existing files are preserved.\r\n"
    "; F1 shows/hides with a 200 ms slide. Shift+F1 changes view in a compatible runtime.\r\n"
    "[Monitor]\r\n"
    "; fps (basic) = frame rate and frame time. overview (standard) = hardware load.\r\n"
    "; details (detailed) = overview + CPU topology and render diagnostics.\r\n"
    "; Missing/invalid values use detailed. Values are case-insensitive.\r\n"
    "detailLevel=detailed\r\n"
    "; left or right. Missing/invalid values use right.\r\n"
    "dockSide=right\r\n";

} // namespace

Settings parse_settings(std::wstring_view detail, std::wstring_view dock) noexcept {
    Settings result;
    if (sunward::sdk::configuration::equals_choice(detail, L"basic") || sunward::sdk::configuration::equals_choice(detail, L"fps")) result.detail_level = SUNWARD_MONITOR_BASIC;
    else if (sunward::sdk::configuration::equals_choice(detail, L"standard") || sunward::sdk::configuration::equals_choice(detail, L"overview")) result.detail_level = SUNWARD_MONITOR_STANDARD;
    if (sunward::sdk::configuration::equals_choice(dock, L"left")) result.dock_side = SUNWARD_MONITOR_LEFT;
    return result;
}

Settings load_settings(const std::filesystem::path& path) noexcept {
    wchar_t detail[32]{}, dock[32]{};
    ini::read_value(path, L"detailLevel", detail);
    ini::read_value(path, L"dockSide", dock);
    return parse_settings(detail, dock);
}

std::string_view default_configuration() noexcept {
    return defaults;
}

} // namespace sunward::performance_monitor
