#pragma once
#include "core/types.h"

#include <SDL3/SDL_gpu.h>

#include <string_view>

namespace neuland::gfx {

// Laedt shaders/compiled/<name>.spv, .dxil oder .wgsl passend zum Backend. name z.B. "sprite.vert".
SDL_GPUShader* loadShader(SDL_GPUDevice* dev, std::string_view name, SDL_GPUShaderStage stage, u32 numSamplers,
                          u32 numUniformBuffers);

} // namespace neuland::gfx
