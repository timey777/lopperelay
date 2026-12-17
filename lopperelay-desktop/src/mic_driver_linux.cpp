#include "mic_driver.h"

#if !defined(_WIN32)

namespace lopperelay {
namespace mic_driver {

bool EnsureInstalled(std::string*)
{
    return true;
}

bool InstallNow(std::string*, bool, bool* needsReboot)
{
    if (needsReboot) *needsReboot = false;
    return true;
}

}  // namespace mic_driver
}  // namespace lopperelay

#endif  // !_WIN32
