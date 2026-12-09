#pragma once
#include <memory>
#include <vector>
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>
#include <glm/vec2.hpp>

static int Wrap(int index, int n)
{
    return ((index % n) + n) % n;
}

template <typename T>
class LoopVector : public std::vector<T> {
public:
    constexpr int WrapIndex(int index) const {
        assert(this->size() > 0);
        return Wrap(index, (int)this->size());
    }
    constexpr T& LookUp(int index) {
        assert(this->size() > 0);
        auto wrapped = WrapIndex(index);
        return this->at(wrapped);
    }
    // Check if index is in range [minIndex, maxIndex)
    constexpr bool IndexInRange(int minIndex, int maxIndex, int index) const {
        assert(this->size() > 0);
        minIndex = WrapIndex(minIndex);
        maxIndex = WrapIndex(maxIndex);
        index = WrapIndex(index);
        if (minIndex < maxIndex) {// Normal case
            return minIndex <= index && index < maxIndex;
        } else {// Disjoint case
            return index < maxIndex || minIndex <= index;
        }
    }
    constexpr bool InFirstHalf(int index) const {
        return WrapIndex(index) < this->size() / 2;
    }
};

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
    LoopVector<glm::vec2> points;
    std::vector<float> migration;
    float GetWorldSeconds() const;

    SDL_AppResult OnQuit() const;

    SDL_AppResult OnRender(float dt);

    SDL_AppResult OnUpdate(float dt);
};

void CompileShader(SDL_GPUShader*& vertexShader);
