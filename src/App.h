#pragma once
#include <memory>
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_log.h>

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
    SDL_GPUBuffer* vertexBuffer;
    SDL_GPUTransferBuffer* transferBuffer;
    bool copied;

    SDL_AppResult OnQuit() const;

    SDL_AppResult OnRender();

    SDL_AppResult OnUpdate();
};

void CompileShader(SDL_GPUShader*& vertexShader);
