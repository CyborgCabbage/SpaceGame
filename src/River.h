#pragma once
#include <vector>
#include <glm/vec2.hpp>
#include "Common.h"

struct SDL_GPUBuffer;
struct SDL_GPUTransferBuffer;
struct SDL_GPUDevice;
struct SDL_GPUCopyPass;
struct SDL_GPURenderPass;

class River {
public:
    River(float _radius, glm::vec3 normal = glm::vec3(0, 0, 1), bool constrained = true);
    void OnUpdate(float dt);
    void ApplyCutoff();
    void OnRenderCopy(float dt, SDL_GPUDevice* device, SDL_GPUCopyPass* pass);
    void OnRenderOpaque(float dt, SDL_GPUDevice* device, SDL_GPURenderPass* pass);
    void OnRenderEnd(float dt, SDL_GPUDevice* device);
private:
    float radius;
    glm::vec3 normal;
    bool constrained;
	LoopVector<glm::vec3> points;
	std::vector<glm::vec3> migration;
    // Single frame
    std::vector<Vertex> vertices;
    SDL_GPUBuffer* vertexBuffer;
    SDL_GPUTransferBuffer* transferBuffer;
};