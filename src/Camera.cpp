#include "Camera.h"
#include <SDL3/SDL_keyboard.h>
#include <span>

Camera::Camera() :
	position(1, 1, 1),
	rotation(glm::identity<glm::quat>()),
	aspectRatio(1.0f)
{
}

void Camera::OnUpdate(float dt)
{
	int numKeys;
	const bool* pressedData = SDL_GetKeyboardState(&numKeys);
	const auto pressed = std::span(pressedData, (size_t)numKeys);
	if (pressed[SDL_SCANCODE_W]) {
		position.y += dt;
	}
	if (pressed[SDL_SCANCODE_S]) {
		position.y -= dt;
	}
	if (pressed[SDL_SCANCODE_D]) {
		position.x += dt;
	}
	if (pressed[SDL_SCANCODE_A]) {
		position.x -= dt;
	}
}

glm::mat4 Camera::GetViewProjectionMatrix() const
{
	auto projection = glm::infinitePerspective(glm::radians(70.0f), aspectRatio, 0.5f);
	auto view = glm::lookAt(position, glm::vec3(0, 0, 0), glm::vec3(0, 0, 1));
	return projection * view;
}
