#pragma once

namespace lopperelay {

bool AutostartSupported();
bool AutostartEnabled();
bool SetAutostart(bool enabled);
bool AutostartHidden();
bool SetAutostartHidden(bool hidden);

}  // namespace lopperelay
