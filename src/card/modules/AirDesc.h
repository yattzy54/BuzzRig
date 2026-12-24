// Air Mix module (25-air): single source of the ID, range, default and host name of its only parameter.
// The ID is prefix + desc id: "air" + "Mix" = airMix. 0 % = off, so there is no switch.
#pragma once

#include "card/ModuleParams.h"

namespace buzzrig::card {

inline constexpr const char* kAirPrefix = "air";

inline ModuleDesc airModuleDesc() {
    ModuleDesc d;
    d.module = "air";
    d.schemaVersion = 1;
    d.params = {{"Mix", ParamKind::Float, 0, 100, 0, {}}};
    return d;
}

inline RegisterOptions airRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {{"AIR Mix", "%", 1.0, 1.0}};
    return o;
}

} // namespace buzzrig::card
