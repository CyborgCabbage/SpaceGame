#pragma once
#include <vector>
#include <span>
#include <glm/vec2.hpp>
#include <SDL3/SDL_stdinc.h>
#include "Common.h"

struct SDL_GPUBuffer;
struct SDL_GPUTransferBuffer;
struct SDL_GPUDevice;
struct SDL_GPUCopyPass;
struct SDL_GPURenderPass;
typedef Uint32 SDL_GPUBufferUsageFlags;

struct BufferPair {
    SDL_GPUBuffer* buffer;
    SDL_GPUTransferBuffer* transfer;
    Uint32 count = 0;
};

struct RiverIsland {
    std::vector<glm::vec3> points;
    float contraction = 0.0f;
};

class River {
public:
    River(float _radius, glm::vec3 normal = glm::vec3(0, 0, 1), bool constrained = true);
    void OnUpdate(float dt);
    void ApplyCutoff();
    void OnRenderCopy(float dt, SDL_GPUDevice* device, SDL_GPUCopyPass* pass);
    void OnRenderOpaque(float dt, SDL_GPUDevice* device, SDL_GPURenderPass* pass);
    void OnRenderEnd(float dt, SDL_GPUDevice* device);
private:
    static BufferPair CreateAndFillBuffer(SDL_GPUDevice* device, SDL_GPUCopyPass* pass, std::span<const std::byte> data, SDL_GPUBufferUsageFlags usage);
    void Simulate(float dt);
    float radius;
    glm::vec3 normal;
    bool constrained;
	LoopVector<glm::vec3> points;
    std::vector<RiverIsland> islands;
	std::vector<glm::vec3> migration;
    // Single frame
    BufferPair vertexBuffers;
    BufferPair indirectBuffers;
};