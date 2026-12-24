#ifndef WEATHER_PARTICLES_H
#define WEATHER_PARTICLES_H

#include <glm/glm.hpp>
#include <cmath>
#include <cstdint>
#include <vector>

// Weather particle centres and sizes, C++ copy of shader/particles.vert so reflections show same snow, petals and dust
// Style numbers follow ParticleStyle: 1 rain, 2 snow, 3 petals, 4 dust
struct WeatherParticle {
	glm::vec3 centre;
	glm::vec2 half_size;
	float fade;
};

inline float particle_hash_unit(uint32_t seed_value)
{
	seed_value ^= seed_value >> 16;
	seed_value *= 0x7feb352dU;
	seed_value ^= seed_value >> 15;
	seed_value *= 0x846ca68bU;
	seed_value ^= seed_value >> 16;
	return static_cast<float>(seed_value & 0xffffffU) / 16777215.0f;
}

inline std::vector<WeatherParticle> compute_weather_particles(int particle_style, int particle_count, glm::vec3 camera_position, float time_seconds, glm::vec3 wind_direction)
{
	std::vector<WeatherParticle> particles;
	const glm::vec3 box_size(36.0f, 18.0f, 36.0f);
	for (int particle_id = 0; particle_id < particle_count; ++particle_id) {
		uint32_t id_value = static_cast<uint32_t>(particle_id);
		glm::vec3 random_base(particle_hash_unit(id_value * 3U + 1U), particle_hash_unit(id_value * 3U + 2U), particle_hash_unit(id_value * 3U + 3U));
		float fall_speed = 1.0f;
		glm::vec2 quad_half_size(0.03f, 0.03f);
		// Steady drift grows with time, sway is a bounded wobble that does not, so flakes never speed up the longer the game runs
		glm::vec3 drift(0.0f);
		glm::vec3 sway(0.0f);
		if (particle_style == 1) { fall_speed = 14.0f; quad_half_size = glm::vec2(0.008f, 0.45f); drift = wind_direction * 1.5f; }
		if (particle_style == 2) { fall_speed = 1.1f; quad_half_size = glm::vec2(0.035f, 0.035f); sway = glm::vec3(std::sin(time_seconds * 0.7f + random_base.x * 30.0f) * 0.7f, 0.0f, std::cos(time_seconds * 0.5f + random_base.z * 30.0f)); }
		if (particle_style == 3) { fall_speed = 0.8f; quad_half_size = glm::vec2(0.05f, 0.03f); drift = wind_direction * 1.2f; sway = glm::vec3(std::sin(time_seconds + random_base.y * 20.0f) * 0.6f, 0.0f, 0.0f); }
		if (particle_style == 4) { fall_speed = 0.05f; quad_half_size = glm::vec2(0.015f, 0.015f); sway = glm::vec3(std::sin(time_seconds * 0.3f + random_base.x * 40.0f), std::cos(time_seconds * 0.4f + random_base.y * 30.0f) * 0.75f, 0.0f); }
		// Own random number for speed, sharing the height one made flakes bunch into layers as time passed
		fall_speed *= 0.75f + 0.5f * particle_hash_unit(id_value * 7U + 13U);
		if (particle_style == 2) {
			float size_random = particle_hash_unit(id_value * 5U + 11U);
			quad_half_size *= 0.8f + 3.2f * size_random * size_random * size_random;
		}
		glm::vec3 travelled = drift * time_seconds + sway - glm::vec3(0.0f, fall_speed * time_seconds, 0.0f);
		glm::vec3 base_position = random_base * box_size + travelled;
		glm::vec3 shifted = base_position - camera_position + box_size * 0.5f;
		// GLSL mod, always positive
		glm::vec3 relative_position = shifted - box_size * glm::floor(shifted / box_size) - box_size * 0.5f;
		glm::vec3 edge_distance = box_size * 0.5f - glm::abs(relative_position);
		float fade = glm::clamp(std::min(std::min(edge_distance.x, edge_distance.y), edge_distance.z) / 3.0f, 0.0f, 1.0f);
		float near_distance = glm::length(relative_position);
		float near_fade = glm::clamp((near_distance - 0.8f) / 1.2f, 0.0f, 1.0f);
		fade *= near_fade * near_fade * (3.0f - 2.0f * near_fade);
		particles.push_back({ camera_position + relative_position, quad_half_size, fade });
	}
	return particles;
}

#endif
