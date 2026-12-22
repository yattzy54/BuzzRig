#pragma once

namespace buzzrig {

// R8 (04-sub-limit): Sub Mix sounds no higher than this. The host parameter keeps 0..100 so that recorded
// automation and saved sessions keep their values; DSP, knobs and host text stop here.
inline constexpr float kChugSubMixMaxPct = 50.0f;

} // namespace buzzrig
