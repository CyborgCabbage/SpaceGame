#pragma once
#include <memory>
#include <vector>
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>
#include <glm/vec2.hpp>
#include "River.h"
#include "Camera.h"

class App {
public:
    App(int argc, char **argv);
    ~App();

    SDL_AppResult Init();

    SDL_AppResult Iterate();

    SDL_AppResult Event(const SDL_Event *event);

    void Quit(SDL_AppResult result) const;

    enum AppLogCategory {
        APP_LOG_CATEGORY_GENERIC = SDL_LOG_CATEGORY_CUSTOM,
    };

private:
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window;
    std::unique_ptr<SDL_GPUDevice, decltype(&SDL_DestroyGPUDevice)> device;
    SDL_GPUGraphicsPipeline* graphicsPipeline;
    Uint64 worldTime;
    Uint64 timeSinceLastUpdate;
    River river0;
    River river1;
    River river2;
    Camera camera;
    float averageMsPerFrame;

    float GetWorldSeconds() const;

    SDL_AppResult OnQuit() const;

    SDL_AppResult OnRender(float dt);

    SDL_AppResult OnUpdate(float dt);
};

void CompileShader(SDL_GPUShader*& vertexShader);
