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

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtx/vector_angle.hpp>
#include <glm/gtx/perpendicular.hpp>
#include <glm/gtx/string_cast.hpp>
#include <glm/gtx/hash.hpp>

const char* shaderSource = R"(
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
  output.position_clip = float4(input.position_local, 1.0);
  output.color = input.color;
  return output;
}

float4 ps_main(vs_out input) : SV_TARGET {
  return float4( input.color, 1.0 ); // must return an RGBA colour
}
)";

struct alignas(16) Vertex {
    glm::vec3 pos;
    float pad0;
    glm::vec3 color;
    float pad1;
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
constexpr int POINT_COUNT = 1024;
constexpr float TAU = 6.28318530718;

App::App(int argc, char **argv): 
    window(nullptr, &SDL_DestroyWindow), 
    device(nullptr, &SDL_DestroyGPUDevice),
    graphicsPipeline(nullptr),
    worldTime(0),
    migration(POINT_COUNT, 0.0f) {
    points.reserve(POINT_COUNT);
    float radius = POINT_COUNT / TAU;
    for (size_t i = 0; i < POINT_COUNT; i++) {
        float angle = i * TAU / POINT_COUNT;
        points.push_back({ radius * sin(angle), radius * cos(angle) });
    }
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

    window.reset(SDL_CreateWindow("Space Game", 1920, 1000, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN));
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

    worldTime = SDL_GetTicksNS();

    return SDL_APP_CONTINUE;
}

SDL_AppResult App::Iterate() {
    auto newWorldTime = SDL_GetTicksNS();
    auto deltaNS = newWorldTime - worldTime;
    worldTime = newWorldTime;
    float dt = deltaNS / (float) SDL_NS_PER_SECOND;
    if (const auto result = OnUpdate(dt); result != SDL_APP_CONTINUE)
        return result;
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
    // Create river mesh
    std::vector<Vertex> vertices;
    for (Uint32 i = 0; i < points.size(); i++) {
        auto color = migration[i] > 0.0f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
        color = glm::mix(glm::vec3(0, 0, 0), color, glm::clamp(glm::abs(migration[i]) * 10.0f, 0.0f, 1.0f));
        glm::vec2 dir{};
        dir += glm::normalize(points.LookUp(i) - points.LookUp(i - 1));
        dir += glm::normalize(points.LookUp(i + 1) - points.LookUp(i));
        dir = glm::normalize(dir);
        glm::vec2 normal(dir.y, -dir.x);
        auto leftPoint = points[i] + normal * 2.0f;
        vertices.push_back(Vertex{
            .pos = glm::vec3{ leftPoint.x, leftPoint.y, 0 } * 0.002f,
            .color = color,
        });
        auto rightPoint = points[i] - normal * 2.0f;
        vertices.push_back(Vertex{
            .pos = glm::vec3{ rightPoint.x, rightPoint.y, 0 } * 0.002f,
            .color = color,
        });
    }
    // Connect end to beginning
    vertices.push_back(vertices[0]);
    vertices.push_back(vertices[1]);

    Uint32 bytes = static_cast<Uint32>(sizeof(Vertex) * vertices.size());
    SDL_GPUBufferCreateInfo vertexBufferCreateInfo{
        .usage = SDL_GPU_BUFFERUSAGE_VERTEX,
        .size = bytes
    };
    auto* vertexBuffer = SDL_CreateGPUBuffer(device.get(), &vertexBufferCreateInfo);
    // Create transfer buffer
    SDL_GPUTransferBufferCreateInfo transferBufferCreateInfo{
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
        .size = bytes
    };
    auto* transferBuffer = SDL_CreateGPUTransferBuffer(device.get(), &transferBufferCreateInfo);
    void* transferDataPtr = SDL_MapGPUTransferBuffer(device.get(),transferBuffer,false);
    std::memcpy(transferDataPtr, vertices.data(), sizeof(Vertex) * vertices.size());
    SDL_UnmapGPUTransferBuffer(device.get(), transferBuffer);
    // Copy Pass
    auto* copyPass = SDL_BeginGPUCopyPass(commandBuffer);
    SDL_GPUTransferBufferLocation source{
        .transfer_buffer = transferBuffer,
        .offset = 0,
    };
    SDL_GPUBufferRegion destination{
        .buffer = vertexBuffer,
        .offset = 0,
        .size = bytes
    };
    SDL_UploadToGPUBuffer(
        copyPass,
        &source,
        &destination,
        false
    );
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
        std::array<SDL_GPUBufferBinding, 1> binding{
            SDL_GPUBufferBinding{
                .buffer = vertexBuffer,
                .offset = 0,
            }
        };
        SDL_BindGPUVertexBuffers(renderPass, 0, binding.data(), binding.size());
        SDL_DrawGPUPrimitives(renderPass, vertices.size(), 1, 0, 0);
        SDL_EndGPURenderPass(renderPass);
    }

    if (!SDL_SubmitGPUCommandBuffer(commandBuffer)) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to submit command buffer: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    // Release buffers
    SDL_ReleaseGPUTransferBuffer(device.get(), transferBuffer);
    SDL_ReleaseGPUBuffer(device.get(), vertexBuffer);

    return SDL_APP_CONTINUE;
}

SDL_AppResult App::OnUpdate(float dt) {
    /*
    A FIRST APPROXIMATION MODEL
    R = Bend radius
    W = Channel width
    A SECOND APPROXIMATION MODEL
    s = Scalar distance downstream
    Ω = Weighting parameter
    Γ = Weighting parameter
    ξ = Some distance upstream
    First approximation of migration using local information at s
    R_0(s) = 
    Second approximation of migration at s
    R_1(s) = Ω * R_0(s) + [Γ * ∫ R_0(s-ξ) * G(ξ) * dξ ] / [∫ G(ξ) * dξ]
    G(ξ) = Weight at distance ξ upstream (α, β, γ are adjustable parameters)

    FIRST MODEL
    Ω = 0
    G(ξ) = e^(-αξ)cos(βξ - γ)
    Γ = 1

    G. PARKER'S MODEL
    Ω = -1
    G(ξ) = e^(-αξ)
    Γ = 2.5

    EXPONENTIAL DECAY TERMS
    C_f = coefficient of friction
    D = average channel depth
    Average velocity at f
    V = V_0 * e^(-C_f * s / D)
    Relative erosion rate
    τ/τ_0 = e^(-2 * C_f * s / D)

    SINUOSITY EFFECTS
    Adjusted rate of migration
    μ = sinuosity
    ε = -2 / 3
    R_1' = R_1 * μ^ε
    */
    constexpr float W = 2.0f;
    constexpr float α = 0.69f * W / 4.0f;
    constexpr float Ω = -1;
    constexpr float Γ = 2.5;
    constexpr float maxLocalCurve = 0.1f;
    float channelLength = 0.0f;
    float downValleyLength = 0.0f;
    float cutoffDistance = W;
    float splitDistance = W * 1.5f;
    // Merge points
    std::unordered_map<glm::ivec2, std::vector<Uint32>> collisionGrid;
    for (Uint32 i = 0; i < points.size(); i++) {
        auto coord = glm::ivec2(glm::floor(points[i] / cutoffDistance));
        collisionGrid[coord].push_back(i);
    }
    std::vector<std::pair<Uint32, Uint32>> spans;
    for (Uint32 i = 0; i < points.size(); i++) {
        auto p0 = points[i];
        Sint32 maxIndex = i + points.size() / 2;
        Uint32 minIndex = i + 1;
        for (; minIndex < maxIndex; minIndex++) {
            auto p1 = points.LookUp(minIndex);
            if (glm::distance(p0, p1) > cutoffDistance) {
                break;
            }
        }
        std::optional<Uint32> endIndex;
        auto coord = glm::ivec2(glm::floor(p0 / cutoffDistance)); 
        for (Sint32 x : { coord.x - 1, coord.x, coord.x + 1}) {
            for (Sint32 y : { coord.y - 1, coord.y, coord.y + 1}) {
                auto it = collisionGrid.find({ x,  y });
                if (it == collisionGrid.end()) {
                    continue;
                }
                for (Uint32 index : it->second) {
                    auto p1 = points[index];
                    if (!points.IndexInRange(minIndex, maxIndex, index)) {
                        continue;
                    }
                    if (glm::distance(p0, p1) > cutoffDistance) {
                        continue;
                    }
                    if (!endIndex.has_value() || points.InFirstHalf(*endIndex - index)) {
                        endIndex = index;
                    }
                }
            }
        }
        // No cutoff was found
        if (!endIndex.has_value()) {
            continue;
        }
        assert(i != *endIndex);
        // Normal Cutoff
        if (*endIndex > i) {
            spans.push_back({ i, *endIndex });
            i = *endIndex;
        }
        // Disjoint Cutoff
        else {
            // Disjoint to end
            spans.push_back({ i, points.size() - 1 });
            // Check if first span overlaps or not
            if (spans[0].first < *endIndex) {//[0] is safe because we just pushed back
                // Extend first to cover whole range
                spans[0].first = 0;
            }
            else {
                // Insert other half of disjoint at beginning so the erase loop works properly
                spans.insert(spans.begin(), { 0, *endIndex });
            }
            break;
        }
    }
    for (Sint32 i = spans.size() - 1; i >= 0; i--) {
         points.erase(points.begin() + spans[i].first, points.begin() + spans[i].second);
    }
    // Normals
    std::vector<glm::vec2> normals(points.size(), glm::zero<glm::vec2>());
    for (Uint32 i = 0; i < points.size(); i++) {
        glm::vec2 dir{};
        dir += glm::normalize(points.LookUp(i) - points.LookUp(i - 1));
        dir += glm::normalize(points.LookUp(i + 1) - points.LookUp(i));
        dir = glm::normalize(dir);
        normals[i] = glm::vec2(dir.y, -dir.x);
    }
    // Local curvature and sinuosity
    std::vector<double> R_0(points.size(), 0.0f);
    for (Uint32 i = 0; i < points.size(); i++) {
        glm::vec2 v1 = points.LookUp(i) - points.LookUp(i - 1);
        glm::vec2 v2 = points.LookUp(i + 1) - points.LookUp(i);
        float angle = glm::orientedAngle(glm::normalize(v1), glm::normalize(v2));
        float curve = (W * angle) / (glm::length(v1) + glm::length(v2));
        R_0[i] = glm::tanh(curve / maxLocalCurve) * maxLocalCurve;
        channelLength += glm::length(v1);
        downValleyLength = std::max(downValleyLength, points[i].x);
    }
    double sinuosity = channelLength / downValleyLength;
    LoopVector<glm::vec2> newPoints;
    migration = {};
    double sumR_0 = 0.0f;
    auto UpdateR_0 = [&](int i) {
        auto v = points.LookUp(i) - points.LookUp(i - 1);
        double span = glm::length(v);
        sumR_0 *= std::exp(-α * span);
        sumR_0 += R_0[i];
    };
    // Loop once to prime sumR_0 (PERF: Could probably only loop a bit of it)
    for (Uint32 i = 0; i < points.size(); i++) {
        UpdateR_0(i);
    }
    for (Uint32 i = 0; i < points.size(); i++) {
        UpdateR_0(i);
        float globalMigration = sumR_0 * α;
        float R_1 = Ω * R_0[i] + Γ * globalMigration;
        //R_1 *= std::pow(sinuosity, - 2 / 3 );
        auto newPoint = points[i] + normals[i] * R_1;
        if (i > 0 && glm::distance(newPoints.back(), newPoint) > 1.5f) {
            newPoints.push_back(glm::mix(newPoints.back(), newPoint, 0.5f));
            migration.push_back(glm::mix(migration.back(), R_1, 0.5f));
        }
        newPoints.push_back(newPoint);
        migration.push_back(R_1);
    }
    // Maybe need to add an extra point at the end to connect the loop
    if (glm::distance(newPoints.back(), newPoints.front()) > 1.5f) {
        newPoints.push_back(glm::mix(newPoints.back(), newPoints.front(), 0.5f));
        migration.push_back(glm::mix(migration.back(), migration.front(), 0.5f));
    }
    points = newPoints;
    return SDL_APP_CONTINUE;
}
