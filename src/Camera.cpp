#include "Camera.h"
#include <SDL3/SDL_keyboard.h>
#include <span>
#include <glm/gtc/quaternion.hpp>
#include "Common.h"
#include <SDL3/SDL_mouse.h>


constexpr float MOVESPEED = 10.0f;
constexpr float MOUSE_SENSITIVITY = 0.002f;

Camera::Camera() :
	position(0, 0, 100.0f),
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
	glm::vec2 mouseRel(0, 0);
	SDL_GetRelativeMouseState(&mouseRel.x, &mouseRel.y);
	rotation.x = glm::clamp(rotation.x + mouseRel.y * MOUSE_SENSITIVITY, -TAU / 4.0f * 0.999f, TAU / 4.0f * 0.999f);
	rotation.y += mouseRel.x * MOUSE_SENSITIVITY;
}

glm::mat4 Camera::GetViewProjectionMatrix() const
{
	auto projection = glm::infinitePerspective(glm::radians(70.0f), aspectRatio, 0.5f);
	auto view = glm::lookAt(position, position +  glm::angleAxis(rotation.y, UP) * glm::angleAxis(rotation.x, RIGHT) * FORWARD, UP);
	return projection * view;
}
