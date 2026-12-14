#include "net/online_version.h"

#include <cstdio>
#include <fstream>

#ifdef __SWITCH__
extern "C" const char ps4nx_build_tag[];
#include "nx/build_version.h"
#endif

#ifndef DCP_PORT_VERSION
#error "DCP_PORT_VERSION comes from the CMake project VERSION"
#endif

namespace dcp::net {
#ifndef _WIN32
namespace {

std::string FirstLine(const char* path) {
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    return line;
}

} // namespace
#endif

bool online_compatible(int remote_protocol) { return remote_protocol == kOnlineProtocolVersion; }

const std::string& port_version() {
#ifdef __SWITCH__
    // PS4NX: the friend list shows the same version as the update and the release (nx/build_version.h).
    static const std::string version = [] {
        char shown[24];
        return ps4nx_version_text(ps4nx_build_tag, shown, sizeof shown) ? std::string(shown) : std::string(ps4nx_build_tag);
    }();
#else
    static const std::string version = DCP_PORT_VERSION;
#endif
    return version;
}

std::string platform_name(bool windows, const std::string& dmi_vendor, const std::string& dmi_product) {
    if (windows) return "Windows";
    if (dmi_vendor == "Valve" && (dmi_product == "Jupiter" || dmi_product == "Galileo")) return "Steam Deck";
    return "Linux";
}

const std::string& host_platform() {
#ifdef _WIN32
    static const std::string platform = platform_name(true, "", "");
#elif defined(__SWITCH__)
    static const std::string platform = "NSW"; // PS4NX: short enough for the friend list column
#else
    static const std::string platform =
        platform_name(false, FirstLine("/sys/class/dmi/id/sys_vendor"), FirstLine("/sys/class/dmi/id/product_name"));
#endif
    return platform;
}

std::string system_type_text(const std::string& platform, const std::string& version) {
    // PS4NX: Switch players show as "NSW v1.6.0" (older Switch builds send "Switch" or "Nintendo Switch").
    const std::string shown = platform == "Switch" || platform == "Nintendo Switch" ? std::string("NSW") : platform;
    return version.empty() ? shown : shown + " \xC2\xB7 v" + version;
}

} // namespace dcp::net

