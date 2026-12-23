#pragma once
// Force-included into every C++ file that sees the NAM core (see nam_core in CMakeLists.txt).
// The core reads model fields with the const json operator[], which on a missing key only asserts: in Release it then
// reads past the end of the map. Turning that assert into an exception makes an incomplete .nam an ordinary load
// error, which NamAmpEngine::buildModel() reports. JSON is parsed on loader threads only, never in processBlock.
#include <stdexcept>

namespace buzzrig::detail {
[[noreturn]] inline void namJsonFail() { throw std::runtime_error("the model file is incomplete or damaged"); }
} // namespace buzzrig::detail

#define JSON_ASSERT(x) ((x) ? static_cast<void>(0) : ::buzzrig::detail::namJsonFail())
