#ifndef WORLD_DEFINITIONS_H
#define WORLD_DEFINITIONS_H

#include <render/mesh_buffer.h>

#include <glm/glm.hpp>
#include <string>

class PropCatalogue;

enum class TrailStyle { footprints, deep_footprints, crushed_path, ripples };

// Sky and light of one place, grows into full world description later
struct WorldDefinition {
	std::string world_name;
	bool is_infinite = true;
	glm::vec3 sky_zenith_colour;
	glm::vec3 sky_horizon_colour;
	glm::vec3 fog_colour;
	float fog_density = 0.02f;
	glm::vec3 celestial_direction;
	glm::vec3 celestial_colour;
	float celestial_angular_radius = 0.05f;
	glm::vec3 key_light_direction;
	glm::vec3 key_light_colour;
	glm::vec3 ambient_sky_colour;
	glm::vec3 ambient_ground_colour;
	float exposure = 1.0f;
	std::string ground_texture = "plain";
	glm::vec3 wind_direction = glm::vec3(1.0f, 0.0f, 0.0f);
};

#endif
