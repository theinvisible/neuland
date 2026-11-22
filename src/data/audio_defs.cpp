#include "data/audio_defs.h"

#include <algorithm>
#include <cmath>

namespace neuland::data {

f32 AudioCurve::eval(f32 v) const {
    const f32 span = max - min;
    if (span <= 0.f) return v > min ? 1.f : 0.f;
    const f32 t = std::clamp((v - min) / span, 0.f, 1.f);
    return exp == 1.f ? t : std::pow(t, exp);
}

int AudioDefs::layerIndex(std::string_view id) const {
    for (usize i = 0; i < layers.size(); ++i)
        if (layers[i].id == id) return static_cast<int>(i);
    return -1;
}

} // namespace neuland::data
