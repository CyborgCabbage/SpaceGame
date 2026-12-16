#include "App.h"

#include <array>
#include <string>
#include <vector>
#include <span>
#include <print>
#include <optional>

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>
#include <SDL3_shadercross/SDL_shadercross.h>

#include <glm/glm.hpp>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/type_ptr.hpp>

const char* shaderSource = R"(

cbuffer uniform_data : register( b0, space1 ) {
    float4x4 view_projection;
};

/* vertex attributes go here to input to the vertex shader */
struct vs_in {
    float3 position_local : POS;
    float3 color : COLOR;
};

/* outputs from vertex shader go here. can be interpolated to pixel shader */
struct vs_out {
    float4 position_clip : SV_POSITION; // required output of VS
    float3 color : COLOR;
};

vs_out vs_main(vs_in input) {
  vs_out output = (vs_out)0; // zero the memory first
  output.position_clip = mul(view_projection, float4(input.position_local, 1.0));
  output.color = input.color;
  return output;
}

float4 ps_main(vs_out input) : SV_TARGET {
  return float4( input.color, 1.0 ); // must return an RGBA colour
}
)";

SDL_GPUShader* CompileShader(SDL_GPUDevice* device, SDL_ShaderCross_ShaderStage stage, const char* entryPoint)
{
    SDL_ShaderCross_HLSL_Info vertexHlslInfo{
        .source = shaderSource,
        .entrypoint = entryPoint,
        .shader_stage = stage
    };
    size_t byteCodeSize;
    Uint8* byteCodeBuffer = (Uint8*)SDL_ShaderCross_CompileSPIRVFromHLSL(&vertexHlslInfo, &byteCodeSize);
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
    worldTime(0),
	timeSinceLastUpdate(0),
    averageMsPerFrame(0),
    river0(100.0f),
    river1(200.0f),
    river2(300.0f) {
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

    window.reset(SDL_CreateWindow("Space Game", 1920, 980, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN));
    if (!window) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to create window: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    SDL_SetWindowRelativeMouseMode(window.get(), true);
    camera.aspectRatio = 1920 / (float)1000;

    std::vector<std::string> gpuDrivers;

    auto gpuDriverCount = SDL_GetNumGPUDrivers();
    gpuDrivers.reserve(gpuDriverCount);
    for (int i = 0; i < gpuDriverCount; ++i)
        gpuDrivers.emplace_back(SDL_GetGPUDriver(i));

    SDL_Log("Supported GPU drivers:");
    for (auto const &supportedGpuDrivers: gpuDrivers)
        SDL_Log("    %s", supportedGpuDrivers.c_str());

    const std::array<std::string, 0> preferredGpuDrivers{ };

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

    SDL_GPUPresentMode presentMode = SDL_GPU_PRESENTMODE_IMMEDIATE;

    //if (SDL_WindowSupportsGPUPresentMode(device.get(), window.get(), SDL_GPU_PRESENTMODE_MAILBOX))
    //    presentMode = SDL_GPU_PRESENTMODE_MAILBOX;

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
    SDL_ShaderCross_Init();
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
    std::array<SDL_GPUVertexAttribute, 2> vertexAttributes{
        SDL_GPUVertexAttribute{
            .location = 0,
            .buffer_slot = 0,
            .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,
            .offset = 0,
        },
        SDL_GPUVertexAttribute{
            .location = 1,
            .buffer_slot = 0,
            .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,
            .offset = 16,
        }
    };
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
        .primitive_type = SDL_GPU_PRIMITIVETYPE_LINESTRIP,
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

    worldTime = SDL_GetTicksNS();

    return SDL_APP_CONTINUE;
}

constexpr int NS_PER_UPDATE = 1.0f / 60.0f * SDL_NS_PER_SECOND;

SDL_AppResult App::Iterate() {
    auto newWorldTime = SDL_GetTicksNS();
    auto deltaNS = newWorldTime - worldTime;
    worldTime = newWorldTime;
	timeSinceLastUpdate += deltaNS;
    float dt = deltaNS / (float) SDL_NS_PER_SECOND;
    while (timeSinceLastUpdate > NS_PER_UPDATE) {
        timeSinceLastUpdate -= NS_PER_UPDATE;
        if (const auto result = OnUpdate(NS_PER_UPDATE / (float)SDL_NS_PER_SECOND); result != SDL_APP_CONTINUE)
            return result;
    }
    if (const auto result = OnRender(dt); result != SDL_APP_CONTINUE)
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
    SDL_ShaderCross_Quit();
}

float App::GetWorldSeconds() const
{
    return worldTime / (double) SDL_NS_PER_SECOND;
}

SDL_AppResult App::OnQuit() const {
    return SDL_APP_SUCCESS;
}

SDL_AppResult App::OnRender(float dt) {
    auto commandBuffer = SDL_AcquireGPUCommandBuffer(device.get());
    alignas(16) auto mat = camera.GetViewProjectionMatrix();
    SDL_PushGPUVertexUniformData(commandBuffer, 0, glm::value_ptr(mat), sizeof(mat));
    // Copy Pass
    auto* copyPass = SDL_BeginGPUCopyPass(commandBuffer);
    river0.OnRenderCopy(dt, device.get(), copyPass);
    river1.OnRenderCopy(dt, device.get(), copyPass);
    river2.OnRenderCopy(dt, device.get(), copyPass);
    SDL_EndGPUCopyPass(copyPass);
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
        river0.OnRenderOpaque(dt, device.get(), renderPass);
        river1.OnRenderOpaque(dt, device.get(), renderPass);
        river2.OnRenderOpaque(dt, device.get(), renderPass);
        SDL_EndGPURenderPass(renderPass);
    }

    if (!SDL_SubmitGPUCommandBuffer(commandBuffer)) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to submit command buffer: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    river0.OnRenderEnd(dt, device.get());
    river1.OnRenderEnd(dt, device.get());
    river2.OnRenderEnd(dt, device.get());
    float factor = std::exp(-2.5f * dt);
    averageMsPerFrame = (1 - factor) * dt + factor * averageMsPerFrame;
    std::println("MS: {:4.0f}", averageMsPerFrame * 1000.0f);
    return SDL_APP_CONTINUE;
}

SDL_AppResult App::OnUpdate(float dt) {
    camera.OnUpdate(dt);
    river0.OnUpdate(dt);
    river1.OnUpdate(dt);
    river2.OnUpdate(dt);
    return SDL_APP_CONTINUE;
}
