#include "River.h"

#include <array>
#include <optional>

#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_gpu.h>

#include <glm/gtx/vector_angle.hpp>
#include <glm/gtx/perpendicular.hpp>
#include <glm/gtx/string_cast.hpp>
#include <glm/gtx/hash.hpp>

constexpr float RIVER_UPDATE_RATE = 100.0f;
constexpr float VALLEY_EXTENT = 15.0f;
constexpr float VALLEY_FORCE = 0.01f;

constexpr float W = 2.0f;
constexpr float α = 0.69f * W / 4.0f;
constexpr float Ω = -0.8;
constexpr float Γ = 2.5;
constexpr float MAX_LOCAL_CURVE = 0.1f;
bool CUTOFF_ENABLED = true;
float CUTOFF_DISTANCE = W;
float SPLIT_DISTANCE = W * 1.5f;

River::River(float radius, glm::vec3 normal, bool constrained) : radius(radius), normal(normal), constrained(constrained) {
    auto rot = glm::quatLookAt(normal, UP);
    int pointCount = radius * TAU / W;
    migration = std::vector(pointCount, 0.0f);
    points.reserve(pointCount);
    for (size_t i = 0; i < pointCount; i++) {
        float angle = i * TAU / pointCount;
        points.push_back(rot * glm::vec3{ pointCount * sin(angle), pointCount * cos(angle), 0.0f });
    }
}

void River::OnUpdate(float dt)
{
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
    // Merge points
    if (CUTOFF_ENABLED) {
        ApplyCutoff();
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
        R_0[i] = glm::tanh(curve / MAX_LOCAL_CURVE) * MAX_LOCAL_CURVE;
    }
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
        auto newPoint = points[i] + normals[i] * R_1 * dt * RIVER_UPDATE_RATE;
        assert(!glm::any(glm::isnan(newPoint)));
        auto valleyDistance = glm::length(newPoint);
        if (valleyDistance > radius + VALLEY_EXTENT) {
            newPoint -= glm::normalize(newPoint) * (valleyDistance - radius - VALLEY_EXTENT) * VALLEY_FORCE;
        }
        else if (valleyDistance < radius - VALLEY_EXTENT) {
            newPoint -= glm::normalize(newPoint) * (valleyDistance - radius + VALLEY_EXTENT) * VALLEY_FORCE;
        }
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
}

void River::ApplyCutoff()
{
    std::unordered_map<glm::ivec2, std::vector<Uint32>> collisionGrid;
    for (Uint32 i = 0; i < points.size(); i++) {
        auto coord = glm::ivec2(glm::floor(points[i] / CUTOFF_DISTANCE));
        collisionGrid[coord].push_back(i);
    }
    std::vector<std::pair<Uint32, Uint32>> spans;
    for (Uint32 i = 0; i < points.size(); i++) {
        auto p0 = points[i];
        Sint32 maxIndex = i + points.size() / 2;
        Uint32 minIndex = i + 1;
        for (; minIndex < maxIndex; minIndex++) {
            auto p1 = points.LookUp(minIndex);
            if (glm::distance(p0, p1) > CUTOFF_DISTANCE) {
                break;
            }
        }
        std::optional<Uint32> endIndex;
        auto coord = glm::ivec2(glm::floor(p0 / CUTOFF_DISTANCE));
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
                    if (glm::distance(p0, p1) > CUTOFF_DISTANCE) {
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
}

void River::OnRenderCopy(float dt, SDL_GPUDevice* device, SDL_GPUCopyPass* pass)
{
    // Create river mesh
    for (Uint32 i = 0; i < points.size(); i++) {
        auto color = migration[i] > 0.0f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
        color = glm::mix(glm::vec3(0, 0, 0), color, glm::clamp(glm::abs(migration[i]) * 10.0f, 0.0f, 1.0f));
        glm::vec2 dir{};
        dir += glm::normalize(points.LookUp(i) - points.LookUp(i - 1));
        dir += glm::normalize(points.LookUp(i + 1) - points.LookUp(i));
        dir = glm::normalize(dir);
        glm::vec2 normal(dir.y, -dir.x);
        auto leftPoint = points[i] + normal;
        vertices.push_back(Vertex{
            .pos = glm::vec3{ leftPoint.x, leftPoint.y, 0 },
            .color = color,
        });
        auto rightPoint = points[i] - normal;
        vertices.push_back(Vertex{
            .pos = glm::vec3{ rightPoint.x, rightPoint.y, 0 },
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
    vertexBuffer = SDL_CreateGPUBuffer(device, &vertexBufferCreateInfo);
    // Create transfer buffer
    SDL_GPUTransferBufferCreateInfo transferBufferCreateInfo{
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
        .size = bytes
    };
    transferBuffer = SDL_CreateGPUTransferBuffer(device, &transferBufferCreateInfo);
    void* transferDataPtr = SDL_MapGPUTransferBuffer(device, transferBuffer, false);
    std::memcpy(transferDataPtr, vertices.data(), sizeof(Vertex) * vertices.size());
    SDL_UnmapGPUTransferBuffer(device, transferBuffer);
    // Copy Pass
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
        pass,
        &source,
        &destination,
        false
    );
}

void River::OnRenderOpaque(float dt, SDL_GPUDevice* device, SDL_GPURenderPass* pass)
{
    std::array<SDL_GPUBufferBinding, 1> binding{
        SDL_GPUBufferBinding{
            .buffer = vertexBuffer,
            .offset = 0,
        }
    };
    SDL_BindGPUVertexBuffers(pass, 0, binding.data(), binding.size());
    SDL_DrawGPUPrimitives(pass, vertices.size(), 1, 0, 0);
}

void River::OnRenderEnd(float dt, SDL_GPUDevice* device)
{
    SDL_ReleaseGPUTransferBuffer(device, transferBuffer);
    SDL_ReleaseGPUBuffer(device, vertexBuffer);
    vertices.clear();
}
