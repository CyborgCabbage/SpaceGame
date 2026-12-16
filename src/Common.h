#pragma once 
#include <glm/vec3.hpp>

constexpr glm::vec3 FORWARD(1.0f, 0.0f, 0.0f);
constexpr glm::vec3 RIGHT(0.0f, 1.0f, 0.0f);
constexpr glm::vec3 UP(0.0f, 0.0f, 1.0f);
constexpr float TAU = 6.28318530718;

struct alignas(16) Vertex {
    glm::vec3 pos;
    float pad0;
    glm::vec3 color;
    float pad1;
};

constexpr int Wrap(int index, int n)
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
        }
        else {// Disjoint case
            return index < maxIndex || minIndex <= index;
        }
    }
    constexpr bool InFirstHalf(int index) const {
        return WrapIndex(index) < this->size() / 2;
    }
};