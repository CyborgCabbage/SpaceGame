#include "Camera.h"
#include <SDL3/SDL_keyboard.h>
#include <span>
#include <glm/gtc/quaternion.hpp>
#include "Common.h"

constexpr glm::vec3 FORWARD(1.0f, 0.0f, 0.0f);
constexpr glm::vec3 RIGHT(0.0f, 1.0f, 0.0f);
constexpr glm::vec3 UP(0.0f, 0.0f, 1.0f);
constexpr float MOVESPEED = 10.0f;
Camera::Camera() :
	position(-2, 0, 0.5),
	rotation(0, 0, 0),
	aspectRatio(1.0f)
{
}

void Camera::OnUpdate(float dt)
{
	int numKeys;
	const bool* pressedData = SDL_GetKeyboardState(&numKeys);
	const auto pressed = std::span(pressedData, (size_t)numKeys);
	// Movement
	glm::vec3 dir(0, 0, 0);
	if (pressed[SDL_SCANCODE_W]) {
		dir.x += 1;
	}
	if (pressed[SDL_SCANCODE_S]) {
		dir.x -= 1;
	}
	if (pressed[SDL_SCANCODE_D]) {
		dir.y += 1;
	}
	if (pressed[SDL_SCANCODE_A]) {
		dir.y -= 1;
	}
	if (pressed[SDL_SCANCODE_LSHIFT]) {
		dir.z += 1;
	}
	if (pressed[SDL_SCANCODE_LCTRL]) {
		dir.z -= 1;
	}
	glm::mat3 conversion{
		glm::angleAxis(rotation.y, UP) * FORWARD,
		glm::angleAxis(rotation.y, UP) * RIGHT,
		UP,
	};
	position += conversion * dir * dt * MOVESPEED;
	// Camera
	glm::vec2 rot(0, 0);
	if (pressed[SDL_SCANCODE_K]) {
		rot.x += 1;
	}
	if (pressed[SDL_SCANCODE_I]) {
		rot.x -= 1;
	}
	if (pressed[SDL_SCANCODE_L]) {
		rot.y += 1;
	}
	if (pressed[SDL_SCANCODE_J]) {
		rot.y -= 1;
	}
	rotation.x = glm::clamp(rotation.x + rot.x * dt, -TAU / 4.0f * 0.999f, TAU / 4.0f * 0.999f);
	rotation.y += rot.y * dt;
}

glm::mat4 Camera::GetViewProjectionMatrix() const
{
	auto projection = glm::infinitePerspective(glm::radians(70.0f), aspectRatio, 0.5f);
	auto view = glm::lookAt(position, position +  glm::angleAxis(rotation.y, UP) * glm::angleAxis(rotation.x, RIGHT) * FORWARD, UP);
	return projection * view;
}
