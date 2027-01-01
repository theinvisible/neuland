#include "gfx/shader.h"

#include "core/log.h"
#include "platform/paths.h"

#include <fstream>
#include <string>
#include <vector>

namespace neuland::gfx {

namespace {
bool readFile(const std::string& path, std::vector<u8>& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    const auto size = f.tellg();
    out.resize(static_cast<usize>(size));
    f.seekg(0);
    f.read(reinterpret_cast<char*>(out.data()), size);
    return f.good();
}
} // namespace

SDL_GPUShader* loadShader(SDL_GPUDevice* dev, std::string_view name, SDL_GPUShaderStage stage, u32 numSamplers,
                          u32 numUniformBuffers) {
    const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(dev);
    SDL_GPUShaderFormat format;
    const char* ext;
    if (formats & SDL_GPU_SHADERFORMAT_SPIRV) {
        format = SDL_GPU_SHADERFORMAT_SPIRV;
        ext = ".spv";
    } else if (formats & SDL_GPU_SHADERFORMAT_DXIL) {
        format = SDL_GPU_SHADERFORMAT_DXIL;
        ext = ".dxil";
#ifdef __EMSCRIPTEN__
    } else if (formats & SDL_GPU_SHADERFORMAT_WGSL) { // only the SDL of the browser version knows it
        format = SDL_GPU_SHADERFORMAT_WGSL;
        ext = ".wgsl";
#endif
    } else {
        log::error("no supported shader format (have SPIRV/DXIL, in the browser WGSL)");
        return nullptr;
    }

    const std::string path = paths::shader(std::string(name) + ext);
    std::vector<u8> code;
    if (!readFile(path, code)) {
        log::error("shader not found: {}", path);
        return nullptr;
    }

    SDL_GPUShaderCreateInfo info{};
    info.code_size = code.size();
    info.code = code.data();
    info.entrypoint = "main";
    info.format = format;
    info.stage = stage;
    info.num_samplers = numSamplers;
    info.num_uniform_buffers = numUniformBuffers;
    SDL_GPUShader* shader = SDL_CreateGPUShader(dev, &info);
    if (!shader) log::error("SDL_CreateGPUShader({}) failed: {}", path, SDL_GetError());
    return shader;
}

} // namespace neuland::gfx
