#include "App.h"

#include <array>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>
#include <glm/glm.hpp>
#include <span>
#include <SDL3_shadercross/SDL_shadercross.h>

const char* shaderSource = R"(
/* vertex attributes go here to input to the vertex shader */
struct vs_in {
    float3 position_local : POS;
};

/* outputs from vertex shader go here. can be interpolated to pixel shader */
struct vs_out {
    float4 position_clip : SV_POSITION; // required output of VS
};

vs_out vs_main(vs_in input) {
  vs_out output = (vs_out)0; // zero the memory first
  output.position_clip = float4(input.position_local, 1.0);
  return output;
}

float4 ps_main(vs_out input) : SV_TARGET {
  return float4( 1.0, 0.0, 1.0, 1.0 ); // must return an RGBA colour
}
)";

struct Vertex {
    glm::vec3 pos;
};

SDL_GPUShader* CompileShader(SDL_GPUDevice* device, SDL_ShaderCross_ShaderStage stage, const char* entryPoint)
{
    SDL_ShaderCross_HLSL_Info vertexHlslInfo{
        .source = shaderSource,
        .entrypoint = entryPoint,
        .shader_stage = stage
    };
    size_t byteCodeSize;
    Uint8* byteCodeBuffer = (Uint8*)SDL_ShaderCross_CompileSPIRVFromHLSL(&vertexHlslInfo, &byteCodeSize);//TODO: Free
    SDL_ShaderCross_SPIRV_Info vertexSpirvInfo{
        .bytecode = byteCodeBuffer,
        .bytecode_size = byteCodeSize,
        .entrypoint = entryPoint,
        .shader_stage = stage
    };
    SDL_ShaderCross_GraphicsShaderMetadata* metadata = SDL_ShaderCross_ReflectGraphicsSPIRV(byteCodeBuffer, byteCodeSize, SDL_PropertiesID{});
    SDL_GPUShader* vertexShader = SDL_ShaderCross_CompileGraphicsShaderFromSPIRV(device, &vertexSpirvInfo, &metadata->resource_info, SDL_PropertiesID{});
    SDL_free(byteCodeBuffer);
    return vertexShader;
}

App::App(int argc, char **argv): 
    window(nullptr, &SDL_DestroyWindow), 
    device(nullptr, &SDL_DestroyGPUDevice), 
    graphicsPipeline(nullptr),
    copied(false) {
}

App::~App()
{
    SDL_ReleaseGPUGraphicsPipeline(device.get(), graphicsPipeline);
}

SDL_AppResult App::Init() {
    SDL_SetAppMetadata("Space Game", "0.1.0", "com.finlaylaidlaw.spacegame");

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to initialize SDL: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    window.reset(SDL_CreateWindow("Space Game", 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN));
    if (!window) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to create window: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    std::vector<std::string> gpuDrivers;

    auto gpuDriverCount = SDL_GetNumGPUDrivers();
    gpuDrivers.reserve(gpuDriverCount);
    for (int i = 0; i < gpuDriverCount; ++i)
        gpuDrivers.emplace_back(SDL_GetGPUDriver(i));

    SDL_Log("Supported GPU drivers:");
    for (auto const &supportedGpuDrivers: gpuDrivers)
        SDL_Log("    %s", supportedGpuDrivers.c_str());

    const std::array<std::string, 1> preferredGpuDrivers{ "vulkan" };

    std::string preferredDriver;

    for (const auto &gpuDriver: preferredGpuDrivers) {
        if (std::ranges::find(gpuDrivers, gpuDriver) != gpuDrivers.end()) {
            preferredDriver = gpuDriver;
            SDL_Log("Using preferred GPU driver: %s", preferredDriver.c_str());
            break;
        }
    }

    device.reset(SDL_CreateGPUDevice(
        SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL, true,
        preferredDriver.size() ? preferredDriver.c_str() : nullptr));

    if (!device) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to create GPU device: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    SDL_Log("Selected GPU driver: %s", SDL_GetGPUDeviceDriver(device.get()));

    if (!SDL_ClaimWindowForGPUDevice(device.get(), window.get())) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to claim window for GPU device: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    SDL_GPUPresentMode presentMode = SDL_GPU_PRESENTMODE_VSYNC;

    if (SDL_WindowSupportsGPUPresentMode(device.get(), window.get(), SDL_GPU_PRESENTMODE_MAILBOX))
        presentMode = SDL_GPU_PRESENTMODE_MAILBOX;

    SDL_SetGPUSwapchainParameters(device.get(), window.get(), SDL_GPU_SWAPCHAINCOMPOSITION_SDR, presentMode);
    
    if (!SDL_ShowWindow(window.get())) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to create window: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    // Color Targets
    SDL_GPUColorTargetDescription colorTargetDesc{
        .format = SDL_GetGPUSwapchainTextureFormat(device.get(), window.get()),
        .blend_state = {}
    };
    
    // Shader
    SDL_GPUShader* vertexShader = CompileShader(device.get(), SDL_SHADERCROSS_SHADERSTAGE_VERTEX, "vs_main");
    SDL_GPUShader* fragmentShader = CompileShader(device.get(), SDL_SHADERCROSS_SHADERSTAGE_FRAGMENT, "ps_main");

    // Vertex buffers
    std::array<SDL_GPUVertexBufferDescription, 1> vertexBufferDesc{
        SDL_GPUVertexBufferDescription{
            .slot = 0,
            .pitch = sizeof(Vertex),
            .input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX,
        }
    };
    std::array<SDL_GPUVertexAttribute, 1> vertexAttributes{
        SDL_GPUVertexAttribute{
            .location = 0,
            .buffer_slot = 0,
            .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,
            .offset = 0,
        }
    };
    SDL_GPUBufferCreateInfo vertexBufferCreateInfo{
        .usage = SDL_GPU_BUFFERUSAGE_VERTEX,
        .size = sizeof(Vertex) * 4,
    };
    vertexBuffer = SDL_CreateGPUBuffer(device.get(), &vertexBufferCreateInfo);
    SDL_GPUTransferBufferCreateInfo transferBufferCreateInfo{
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
        .size = sizeof(Vertex) * 4,
    };
    transferBuffer = SDL_CreateGPUTransferBuffer(device.get(), &transferBufferCreateInfo);
    void* transferDataPtr = SDL_MapGPUTransferBuffer(
        device.get(),
        transferBuffer,
        false
    );
    auto* transferData = (Vertex*)transferDataPtr;
    transferData[0] = Vertex{ .pos = { -0.5, -0.5, 0 } };
    transferData[1] = Vertex{ .pos = { -0.5, 0.5, 0 } };
    transferData[2] = Vertex{ .pos = { 0.5, -0.5, 0 } };
    transferData[3] = Vertex{ .pos = { 0.5, 0.5, 0 } };
    SDL_UnmapGPUTransferBuffer(device.get(), transferBuffer);
    // Pipeline
    SDL_GPUGraphicsPipelineCreateInfo info{
        .vertex_shader = vertexShader,
        .fragment_shader = fragmentShader,
        .vertex_input_state = SDL_GPUVertexInputState{
            .vertex_buffer_descriptions = vertexBufferDesc.data(),
            .num_vertex_buffers = (Uint32)vertexBufferDesc.size(),
            .vertex_attributes = vertexAttributes.data(),
            .num_vertex_attributes = (Uint32)vertexAttributes.size(),
        },
        .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP,
        .rasterizer_state = SDL_GPURasterizerState{
            .fill_mode = SDL_GPU_FILLMODE_FILL,
            .cull_mode = SDL_GPU_CULLMODE_NONE,//TODO: Change to backface
            .front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE,
            .enable_depth_bias = false,
            .enable_depth_clip = false,
        },
        .multisample_state = SDL_GPUMultisampleState{
            .sample_count = SDL_GPU_SAMPLECOUNT_1,
            .enable_alpha_to_coverage = false,
        },
        .depth_stencil_state = {},
        .target_info = SDL_GPUGraphicsPipelineTargetInfo{
            .color_target_descriptions = &colorTargetDesc,
            .num_color_targets = 1,
            .has_depth_stencil_target = false,
        }
    };
    graphicsPipeline = SDL_CreateGPUGraphicsPipeline(device.get(), &info);

    return SDL_APP_CONTINUE;
}

SDL_AppResult App::Iterate() {
    if (const auto result = OnUpdate(); result != SDL_APP_CONTINUE)
        return result;
    if (const auto result = OnRender(); result != SDL_APP_CONTINUE)
        return result;
    return SDL_APP_CONTINUE;
}

SDL_AppResult App::Event(const SDL_Event *event) {
    switch (event->type) {
        case SDL_EVENT_QUIT:
            return OnQuit();
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            if (SDL_GetWindowID(window.get()) == event->window.windowID)
                return OnQuit();
        default: return SDL_APP_CONTINUE;
    }
}

void App::Quit(SDL_AppResult result) const {
    SDL_WaitForGPUIdle(device.get());
    SDL_ReleaseWindowFromGPUDevice(device.get(), window.get());
}

SDL_AppResult App::OnQuit() const {
    return SDL_APP_SUCCESS;
}

SDL_AppResult App::OnRender() {
    auto commandBuffer = SDL_AcquireGPUCommandBuffer(device.get());
    // Copy Pass
    if (!copied) {
        copied = true;
        auto* copyPass = SDL_BeginGPUCopyPass(commandBuffer);
        SDL_GPUTransferBufferLocation source{
            .transfer_buffer = transferBuffer,
            .offset = 0,
        };
        SDL_GPUBufferRegion destination{
            .buffer = vertexBuffer,
            .offset = 0,
            .size = sizeof(Vertex) * 4,
        };
        SDL_UploadToGPUBuffer(
            copyPass,
            &source,
            &destination,
            false
        );
        SDL_EndGPUCopyPass(copyPass);
    }
    // Remder Pass
    SDL_GPUTexture *swapchainTexture{};
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(commandBuffer, window.get(), &swapchainTexture, nullptr, nullptr)) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to acquire swapchain texture: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    if (swapchainTexture) {
        const std::array colorTargetInfos{
            SDL_GPUColorTargetInfo{
                .texture = swapchainTexture,
                .clear_color = SDL_FColor{0.0f, 0.1f, 0.2f, 1.0f},
                .load_op = SDL_GPU_LOADOP_CLEAR,
                .store_op = SDL_GPU_STOREOP_STORE,
            }
        };
        const auto renderPass = SDL_BeginGPURenderPass(commandBuffer, colorTargetInfos.data(), colorTargetInfos.size(), nullptr);
        SDL_BindGPUGraphicsPipeline(renderPass, graphicsPipeline);
        std::array<SDL_GPUBufferBinding, 1> binding{
            SDL_GPUBufferBinding{
                .buffer = vertexBuffer,
                .offset = 0,
            }
        };
        SDL_BindGPUVertexBuffers(renderPass, 0, binding.data(), binding.size());
        SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
        SDL_EndGPURenderPass(renderPass);
    }

    if (!SDL_SubmitGPUCommandBuffer(commandBuffer)) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to submit command buffer: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    return SDL_APP_CONTINUE;
}

SDL_AppResult App::OnUpdate() {
    return SDL_APP_CONTINUE;
}
