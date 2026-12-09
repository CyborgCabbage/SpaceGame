#pragma once
#include <glm/vec3.hpp>
#include <glm/ext/quaternion_float.hpp>

class Camera {
public:
	Camera();
	void OnUpdate(float dt);
	glm::vec3 position;
	glm::vec3 rotation;
	float aspectRatio;
	glm::mat4 GetViewProjectionMatrix() const;
};