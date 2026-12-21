#include "cpu_ray_tracer.h"

#include <world/trail_mark_shape.h>

#include <core/hash_noise.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace {

const float pi_value = 3.14159265f;
const int maximum_effective_samples = 64;

inline float next_random_unit(uint32_t &random_state)
{
	random_state ^= random_state << 13;
	random_state ^= random_state >> 17;
	random_state ^= random_state << 5;
	return static_cast<float>(random_state >> 8) * (1.0f / 16777216.0f);
}

TracerRay make_ray(glm::vec3 origin, glm::vec3 direction)
{
	TracerRay ray;
	ray.origin = origin;
	ray.direction = direction;
	// Tiny guard keeps division finite on axis aligned rays
	ray.inverse_direction = 1.0f / glm::vec3(
		std::fabs(direction.x) > 1e-8f ? direction.x : 1e-8f,
		std::fabs(direction.y) > 1e-8f ? direction.y : 1e-8f,
		std::fabs(direction.z) > 1e-8f ? direction.z : 1e-8f);
	return ray;
}

void build_tangent_frame(glm::vec3 normal, glm::vec3 &tangent, glm::vec3 &bitangent)
{
	glm::vec3 helper_axis = std::fabs(normal.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
	tangent = glm::normalize(glm::cross(helper_axis, normal));
	bitangent = glm::cross(normal, tangent);
}

// Same hash, noise and cloud maths as sky_common.glsl
float sky_hash_unit(int lattice_x, int lattice_y)
{
	uint32_t hashed_value = static_cast<uint32_t>(lattice_x) * 0x8da6b343u ^ static_cast<uint32_t>(lattice_y) * 0xd8163841u;
	hashed_value ^= hashed_value >> 16;
	hashed_value *= 0x7feb352du;
	hashed_value ^= hashed_value >> 15;
	hashed_value *= 0x846ca68bu;
	hashed_value ^= hashed_value >> 16;
	return static_cast<float>(hashed_value & 0xffffffu) / 16777215.0f;
}

float sky_value_noise(glm::vec2 position)
{
	glm::vec2 cell = glm::floor(position);
	glm::vec2 fraction = position - cell;
	glm::vec2 fade = fraction * fraction * (3.0f - 2.0f * fraction);
	int cell_x = static_cast<int>(cell.x), cell_y = static_cast<int>(cell.y);
	float corner_00 = sky_hash_unit(cell_x, cell_y);
	float corner_10 = sky_hash_unit(cell_x + 1, cell_y);
	float corner_01 = sky_hash_unit(cell_x, cell_y + 1);
	float corner_11 = sky_hash_unit(cell_x + 1, cell_y + 1);
	return glm::mix(glm::mix(corner_00, corner_10, fade.x), glm::mix(corner_01, corner_11, fade.x), fade.y);
}

float cloud_density(glm::vec2 position)
{
	float density_sum = 0.0f;
	float amplitude = 0.5f;
	for (int octave_index = 0; octave_index < 4; ++octave_index) {
		density_sum += amplitude * sky_value_noise(position);
		position = position * 2.03f + glm::vec2(17.1f, 9.3f);
		amplitude *= 0.5f;
	}
	return density_sum / 0.9375f;
}

float smooth_step_between(float edge_low, float edge_high, float value)
{
	float unit_value = std::clamp((value - edge_low) / (edge_high - edge_low), 0.0f, 1.0f);
	return unit_value * unit_value * (3.0f - 2.0f * unit_value);
}

float cloud_bank_density(glm::vec3 view_direction, const TracerFrameSettings &frame_settings)
{
	glm::vec2 horizontal(view_direction.x + 1e-5f, view_direction.z + 1e-5f);
	float height = std::max(view_direction.y, 0.0f);
	glm::vec2 noise_position = glm::normalize(horizontal) * (2.6f + height * 2.6f) + glm::vec2(frame_settings.time_seconds * 0.004f, 0.0f);
	return cloud_density(noise_position) - height * 0.7f;
}

glm::vec3 add_clouds(glm::vec3 base_colour, glm::vec3 view_direction, const TracerFrameSettings &frame_settings)
{
	if (frame_settings.cloud_coverage <= 0.0f || view_direction.y <= 0.0f) return base_colour;
	float threshold = 1.0f - frame_settings.cloud_coverage;
	float density = cloud_bank_density(view_direction, frame_settings);
	float cloud_mask = smooth_step_between(threshold, threshold + 0.02f, density);
	float density_above = cloud_bank_density(glm::normalize(view_direction + glm::vec3(0.0f, 0.025f, 0.0f)), frame_settings);
	glm::vec3 cloud_colour = density_above < density - 0.012f ? frame_settings.cloud_lit_colour : frame_settings.cloud_shadow_colour;
	float base_fade = smooth_step_between(0.0f, 0.03f, view_direction.y);
	return glm::mix(base_colour, cloud_colour, cloud_mask * base_fade);
}

glm::vec3 sky_above_horizon(glm::vec3 view_direction, const TracerFrameSettings &frame_settings)
{
	float elevation = std::clamp(view_direction.y, -0.2f, 1.0f);
	glm::vec3 gradient_colour = glm::mix(frame_settings.sky_horizon_colour, frame_settings.sky_zenith_colour, std::pow(std::max(elevation, 0.0f), 0.55f));
	float angle_to_disc = std::acos(std::clamp(glm::dot(view_direction, frame_settings.celestial_direction), -1.0f, 1.0f));
	float disc_radius = frame_settings.celestial_angular_radius;
	float disc_mask = disc_radius > 0.0f ? 1.0f - smooth_step_between(disc_radius * 0.85f, disc_radius, angle_to_disc) : 0.0f;
	float halo = std::exp(-angle_to_disc * 14.0f) * 0.05f + std::exp(-angle_to_disc * 4.0f) * 0.008f;
	return add_clouds(gradient_colour + frame_settings.celestial_colour * (disc_mask + halo), view_direction, frame_settings);
}

// Periodic value noise, same lattice wrap as water_periodic_noise in sky_common.glsl
int positive_modulo(int value, int period)
{
	return ((value % period) + period) % period;
}

float water_periodic_noise(glm::vec2 position, int period_x, int period_y)
{
	glm::vec2 cell = glm::floor(position);
	glm::vec2 fraction = position - cell;
	glm::vec2 fade = fraction * fraction * (3.0f - 2.0f * fraction);
	int low_x = positive_modulo(static_cast<int>(cell.x), period_x), low_y = positive_modulo(static_cast<int>(cell.y), period_y);
	int high_x = positive_modulo(static_cast<int>(cell.x) + 1, period_x), high_y = positive_modulo(static_cast<int>(cell.y) + 1, period_y);
	float bottom_row = glm::mix(sky_hash_unit(low_x, low_y), sky_hash_unit(high_x, low_y), fade.x);
	float top_row = glm::mix(sky_hash_unit(low_x, high_y), sky_hash_unit(high_x, high_y), fade.x);
	return glm::mix(bottom_row, top_row, fade.y);
}

glm::vec2 water_noise_slope(glm::vec2 noise_position, int period_x, int period_y)
{
	float centre_value = water_periodic_noise(noise_position, period_x, period_y);
	return glm::vec2(water_periodic_noise(noise_position + glm::vec2(0.5f, 0.0f), period_x, period_y) - centre_value,
		water_periodic_noise(noise_position + glm::vec2(0.0f, 0.5f), period_x, period_y) - centre_value);
}

glm::vec2 water_wake_slope(glm::vec2 local_xz, const TracerFrameSettings &frame_settings)
{
	glm::vec2 slope_sum(0.0f);
	for (const glm::vec4 &wake_source : frame_settings.water_wake_sources) {
		glm::vec2 offset_from_step = local_xz - glm::vec2(wake_source.x, wake_source.y);
		float distance_from_step = glm::length(offset_from_step);
		float front_radius = 0.15f + wake_source.z * 1.1f;
		float distance_behind_front = front_radius - distance_from_step;
		if (distance_behind_front < 0.0f || distance_behind_front > 1.3f) continue;
		float envelope = smooth_step_between(0.0f, 0.06f, distance_behind_front) * std::exp(-distance_behind_front * 2.4f) * std::exp(-wake_source.z * 0.8f) / (1.0f + front_radius * 0.9f);
		slope_sum += offset_from_step / std::max(distance_from_step, 1e-3f) * std::cos(distance_behind_front * 15.0f) * envelope * wake_source.w;
	}
	return slope_sum;
}

glm::vec3 water_ripple_normal(glm::vec2 local_xz, float view_distance, const TracerFrameSettings &frame_settings)
{
	const float water_wave_unit = 6.2831853f / 256.0f;
	float time_seconds = frame_settings.time_seconds;
	// Same low poly facets as sky_common.glsl, flat triangles half a metre across that blend to smooth far away
	const float water_facet_size = 0.5f;
	glm::vec2 true_xz = local_xz + frame_settings.water_world_offset;
	glm::vec2 facet_position = true_xz / water_facet_size;
	glm::vec2 facet_cell = glm::floor(facet_position);
	glm::vec2 inside_cell = facet_position - facet_cell;
	glm::vec2 triangle_centre = inside_cell.x + inside_cell.y > 1.0f ? glm::vec2(2.0f / 3.0f) : glm::vec2(1.0f / 3.0f);
	glm::vec2 faceted_xz = (facet_cell + triangle_centre) * water_facet_size;
	glm::vec2 world_xz = glm::mix(faceted_xz, true_xz, smooth_step_between(16.0f, 40.0f, view_distance));
	glm::vec2 slope(
		0.018f * std::cos(world_xz.x * 69.0f * water_wave_unit + time_seconds * 1.1f) + 0.01f * std::cos(world_xz.x * 126.0f * water_wave_unit + world_xz.y * 53.0f * water_wave_unit + time_seconds * 1.7f),
		0.018f * std::cos(world_xz.y * 77.0f * water_wave_unit + time_seconds * 0.9f) + 0.01f * std::cos(world_xz.y * 110.0f * water_wave_unit - world_xz.x * 45.0f * water_wave_unit + time_seconds * 1.5f));
	float chop_strength = 1.0f - smooth_step_between(8.0f, 30.0f, view_distance);
	if (chop_strength > 0.0f) {
		glm::vec2 texel_xz = world_xz;
		glm::vec2 streak_slope = water_noise_slope(texel_xz * glm::vec2(0.75f, 2.5f) + glm::vec2(time_seconds * 0.3f, time_seconds * 0.08f), 192, 640);
		glm::vec2 cross_slope = water_noise_slope(texel_xz * glm::vec2(3.0f, 2.25f) - glm::vec2(time_seconds * 0.5f, time_seconds * 0.6f), 768, 576);
		slope += (streak_slope * glm::vec2(0.75f, 2.5f) * 0.07f + cross_slope * glm::vec2(3.0f, 2.25f) * 0.018f) * chop_strength;
	}
	slope += water_wake_slope(world_xz - frame_settings.water_world_offset, frame_settings);
	return glm::normalize(glm::vec3(-slope.x, 1.0f, -slope.y));
}

float water_glint(glm::vec2 local_xz, float view_distance, const TracerFrameSettings &frame_settings)
{
	glm::vec2 texel_position = glm::floor((local_xz + frame_settings.water_world_offset) * 6.0f);
	int texel_x = positive_modulo(static_cast<int>(texel_position.x), 1536), texel_y = positive_modulo(static_cast<int>(texel_position.y), 1536);
	int twinkle_step = static_cast<int>(std::floor(frame_settings.time_seconds * 3.0f));
	float texel_random = sky_hash_unit(texel_x + twinkle_step * 7919, texel_y + twinkle_step * 104729);
	return (texel_random >= 0.992f ? 1.0f : 0.0f) * (1.0f - smooth_step_between(3.0f, 16.0f, view_distance));
}

// Same as sky_radiance in sky_common.glsl, open water worlds show water below horizon
glm::vec3 sky_radiance(glm::vec3 view_direction, const TracerFrameSettings &frame_settings)
{
	if (frame_settings.water_horizon_enabled && view_direction.y < 0.0f) {
		glm::vec3 reflected_direction = glm::reflect(view_direction, glm::vec3(0.0f, 1.0f, 0.0f));
		reflected_direction.y = std::fabs(reflected_direction.y);
		return glm::mix(frame_settings.water_albedo * frame_settings.ambient_sky_colour, sky_above_horizon(reflected_direction, frame_settings), frame_settings.water_reflectivity);
	}
	return sky_above_horizon(view_direction, frame_settings);
}

// Same hemisphere ambient as scene.frag
glm::vec3 hemisphere_ambient(glm::vec3 direction, const TracerFrameSettings &frame_settings)
{
	return glm::mix(frame_settings.ambient_ground_colour, frame_settings.ambient_sky_colour, direction.y * 0.5f + 0.5f);
}

}

void CpuRayTracer::start(int new_image_width, int new_image_height)
{
	width = pending_width = new_image_width;
	height = pending_height = new_image_height;
	accumulation_sums.assign(static_cast<size_t>(width) * height, glm::vec3(0.0f));
	primary_surfaces.assign(static_cast<size_t>(width) * height, PrimarySurface());
	pixel_sample_counts.assign(static_cast<size_t>(width) * height, 0);
	// Leave one core for raster thread
	worker_thread_count = std::max(1, static_cast<int>(std::thread::hardware_concurrency()) - 1);
	keep_running = true;
	workers_shutting_down = false;
	for (int worker_index = 0; worker_index < worker_thread_count; ++worker_index) {
		worker_threads.emplace_back(&CpuRayTracer::worker_loop, this, worker_index);
	}
	tracer_thread = std::thread(&CpuRayTracer::tracer_loop, this);
}

void CpuRayTracer::stop()
{
	keep_running = false;
	snapshot_ready_signal.notify_all();
	if (tracer_thread.joinable()) tracer_thread.join();
	{
		std::lock_guard<std::mutex> worker_lock(worker_mutex);
		workers_shutting_down = true;
		worker_generation++;
	}
	worker_start_signal.notify_all();
	for (std::thread &worker_thread : worker_threads) {
		if (worker_thread.joinable()) worker_thread.join();
	}
	worker_threads.clear();
}

void CpuRayTracer::resize(int new_image_width, int new_image_height)
{
	std::lock_guard<std::mutex> snapshot_lock(snapshot_mutex);
	pending_width = new_image_width;
	pending_height = new_image_height;
	pending_restart = true;
}

void CpuRayTracer::submit_snapshot(std::shared_ptr<TracerSceneSnapshot> scene_snapshot, bool restart_accumulation)
{
	{
		std::lock_guard<std::mutex> snapshot_lock(snapshot_mutex);
		pending_snapshot = std::move(scene_snapshot);
		pending_restart = pending_restart || restart_accumulation;
	}
	snapshot_ready_signal.notify_one();
}

bool CpuRayTracer::take_finished_image(std::vector<glm::vec3> &output_pixels, int &samples_per_pixel, int &image_width_out, int &image_height_out)
{
	std::lock_guard<std::mutex> output_lock(output_mutex);
	if (!has_unread_image) return false;
	output_pixels = finished_pixels;
	samples_per_pixel = finished_samples_per_pixel;
	image_width_out = finished_width;
	image_height_out = finished_height;
	has_unread_image = false;
	return true;
}

bool CpuRayTracer::find_closest_hit(const TracerRay &ray, float maximum_distance, RayHit &closest_hit) const
{
	bool hit_static = static_hierarchy.intersect_closest(ray, maximum_distance, closest_hit);
	bool hit_dynamic = dynamic_hierarchy.intersect_closest(ray, closest_hit.distance, closest_hit);
	return hit_static || hit_dynamic;
}

bool CpuRayTracer::is_occluded(const TracerRay &ray, float maximum_distance) const
{
	return dynamic_hierarchy.intersect_any(ray, maximum_distance, &light_blocking_by_material) || static_hierarchy.intersect_any(ray, maximum_distance, &light_blocking_by_material);
}

namespace {

const float trail_grid_cell_size = 2.0f;

int64_t trail_grid_key(int cell_x, int cell_z)
{
	return (static_cast<int64_t>(cell_x) << 32) ^ static_cast<int64_t>(static_cast<uint32_t>(cell_z));
}

}

void CpuRayTracer::build_trail_mark_grid(const TracerFrameSettings &frame_settings)
{
	trail_mark_grid.clear();
	float reach = glm::length(trail_mark_half_size(frame_settings.trail_style));
	for (uint32_t mark_index = 0; mark_index < frame_settings.trail_marks.size(); ++mark_index) {
		const glm::vec4 &trail_mark = frame_settings.trail_marks[mark_index];
		int first_x = static_cast<int>(std::floor((trail_mark.x - reach) / trail_grid_cell_size));
		int last_x = static_cast<int>(std::floor((trail_mark.x + reach) / trail_grid_cell_size));
		int first_z = static_cast<int>(std::floor((trail_mark.y - reach) / trail_grid_cell_size));
		int last_z = static_cast<int>(std::floor((trail_mark.y + reach) / trail_grid_cell_size));
		for (int cell_x = first_x; cell_x <= last_x; ++cell_x) {
			for (int cell_z = first_z; cell_z <= last_z; ++cell_z) {
				trail_mark_grid[trail_grid_key(cell_x, cell_z)].push_back(mark_index);
			}
		}
	}
}

glm::vec3 CpuRayTracer::trail_tint_at(glm::vec3 position, const TracerFrameSettings &frame_settings) const
{
	auto found_cell = trail_mark_grid.find(trail_grid_key(static_cast<int>(std::floor(position.x / trail_grid_cell_size)), static_cast<int>(std::floor(position.z / trail_grid_cell_size))));
	if (found_cell == trail_mark_grid.end()) return glm::vec3(1.0f);
	glm::vec2 half_size = trail_mark_half_size(frame_settings.trail_style);
	glm::vec3 tint(1.0f);
	for (uint32_t mark_index : found_cell->second) {
		const glm::vec4 &trail_mark = frame_settings.trail_marks[mark_index];
		glm::vec2 offset(position.x - trail_mark.x, position.z - trail_mark.y);
		// Into mark frame: undo its turn about y, then scale by its size
		float cosine_yaw = std::cos(trail_mark.z), sine_yaw = std::sin(trail_mark.z);
		glm::vec2 mark_uv((cosine_yaw * offset.x - sine_yaw * offset.y) / half_size.x, (sine_yaw * offset.x + cosine_yaw * offset.y) / half_size.y);
		if (std::fabs(mark_uv.x) > 1.0f || std::fabs(mark_uv.y) > 1.0f) continue;
		float strength = trail_mark_strength(frame_settings.trail_style, mark_uv, trail_mark.w);
		// Marks multiply each other where they overlap, same as multiply blend on screen
		if (strength > 0.003f) tint *= glm::mix(glm::vec3(1.0f), frame_settings.trail_colour, strength);
	}
	return tint;
}

glm::vec3 CpuRayTracer::trace_path(TracerRay ray, const TracerSceneSnapshot &scene_snapshot, uint32_t &random_state, int bounce_depth, PrimarySurface *primary_surface) const
{
	const TracerFrameSettings &frame_settings = scene_snapshot.frame_settings;
	RayHit closest_hit;
	bool found_hit = find_closest_hit(ray, 400.0f, closest_hit);
	float skipped_distance = 0.0f;
	for (int skip_count = 0; primary_surface && found_hit && closest_hit.triangle->material_index == frame_settings.particle_material_index && skip_count < 4; ++skip_count) {
		skipped_distance += closest_hit.distance + 1e-3f;
		ray = make_ray(ray.origin + ray.direction * (closest_hit.distance + 1e-3f), ray.direction);
		closest_hit = RayHit();
		found_hit = find_closest_hit(ray, 400.0f, closest_hit);
	}

	// Standing water: a ray coming down through surface splits into reflection and a tinted ray through water,
	// same Fresnel, absorption and ripples as water_surface.frag
	float water_height = frame_settings.standing_water_level;
	if (frame_settings.standing_water_enabled && ray.origin.y > water_height && ray.direction.y < 0.0f) {
		float surface_distance = (water_height - ray.origin.y) / ray.direction.y;
		if (!found_hit || surface_distance < closest_hit.distance) {
			glm::vec3 surface_point = ray.origin + ray.direction * surface_distance;
			float view_distance = glm::length(surface_point - frame_settings.camera_position);
			glm::vec3 rippled_normal = water_ripple_normal(glm::vec2(surface_point.x, surface_point.z), view_distance, frame_settings);
			float facing = std::clamp(glm::dot(-ray.direction, rippled_normal), 0.0f, 1.0f);
			float fresnel = 0.12f + 0.88f * std::pow(1.0f - facing, 5.0f);
			// Exact path to whatever sits under surface, so uneven floors and legs tint by their true depth
			float path_length = found_hit ? std::min(closest_hit.distance - surface_distance, 30.0f) : 30.0f;
			glm::vec3 transmittance = glm::exp(-frame_settings.standing_water_absorption * path_length);
			glm::vec3 under_colour = trace_path(make_ray(surface_point + ray.direction * 1e-3f, ray.direction), scene_snapshot, random_state, bounce_depth, primary_surface);
			glm::vec3 refracted_colour = under_colour * transmittance + frame_settings.standing_water_scatter_colour * (1.0f - transmittance);
			glm::vec3 reflected_colour = frame_settings.fog_colour_for_water;
			if (bounce_depth < 2) {
				glm::vec3 reflected_direction = glm::reflect(ray.direction, rippled_normal);
				reflected_direction.y = std::fabs(reflected_direction.y);
				reflected_colour = trace_path(make_ray(surface_point + glm::vec3(0.0f, 1e-3f, 0.0f), reflected_direction), scene_snapshot, random_state, bounce_depth + 1, nullptr);
			}
			// Ripple marks sit on water surface, so they tint surface itself
			return glm::mix(refracted_colour, reflected_colour, fresnel) * trail_tint_at(surface_point, frame_settings);
		}
	}
	if (!found_hit) {
		return sky_radiance(ray.direction, frame_settings);
	}

	const TracerTriangle &hit_triangle = *closest_hit.triangle;
	glm::vec3 hit_position = ray.origin + ray.direction * closest_hit.distance;
	glm::vec3 surface_normal = hit_triangle.face_normal;
	// Two sided surfaces, normal always faces incoming ray
	if (glm::dot(surface_normal, ray.direction) > 0.0f) surface_normal = -surface_normal;

	const TracerMaterial &material = scene_snapshot.materials[std::min<size_t>(hit_triangle.material_index, scene_snapshot.materials.size() - 1)];
	float weight_a = 1.0f - closest_hit.barycentric_u - closest_hit.barycentric_v;
	glm::vec2 hit_uv = hit_triangle.uv_a * weight_a + hit_triangle.uv_b * closest_hit.barycentric_u + hit_triangle.uv_c * closest_hit.barycentric_v;
	glm::vec3 albedo = hit_triangle.albedo_tint;
	if (material.albedo_image) albedo *= material.albedo_image->sample_linear_repeat(hit_uv);

	glm::vec3 offset_origin = hit_position + surface_normal * 2e-3f;
	if (primary_surface) {
		primary_surface->albedo = albedo;
		primary_surface->normal = surface_normal;
		primary_surface->distance = closest_hit.distance + skipped_distance;
		primary_surface->has_hit = true;
		primary_surface->is_mirror = material.mirror_reflectivity > 0.3f || material.glass_refractive_index > 0.0f;
	}

	// Glass: Fresnel splits ray into reflection and refraction, Snell's law bends refracted ray at each face
	if (material.glass_refractive_index > 0.0f) {
		const int glass_depth_limit = 5;
		if (bounce_depth >= glass_depth_limit) return sky_radiance(ray.direction, frame_settings) * albedo;
		glm::vec3 geometric_normal = hit_triangle.face_normal;
		bool entering_glass = glm::dot(ray.direction, geometric_normal) < 0.0f;
		glm::vec3 facing_normal = entering_glass ? geometric_normal : -geometric_normal;
		float index_ratio = entering_glass ? 1.0f / material.glass_refractive_index : material.glass_refractive_index;
		float cosine_in = std::clamp(-glm::dot(ray.direction, facing_normal), 0.0f, 1.0f);
		float base_reflectance = std::pow((material.glass_refractive_index - 1.0f) / (material.glass_refractive_index + 1.0f), 2.0f);
		float fresnel = base_reflectance + (1.0f - base_reflectance) * std::pow(1.0f - cosine_in, 5.0f);
		// Snell's law written out, past critical angle all light reflects inside glass
		float sine_squared_out = index_ratio * index_ratio * (1.0f - cosine_in * cosine_in);
		glm::vec3 refracted_direction(0.0f);
		if (sine_squared_out >= 1.0f) {
			fresnel = 1.0f;
		} else {
			refracted_direction = index_ratio * ray.direction + (index_ratio * cosine_in - std::sqrt(1.0f - sine_squared_out)) * facing_normal;
		}
		glm::vec3 reflected_direction = glm::reflect(ray.direction, facing_normal);
		glm::vec3 reflected_colour = trace_path(make_ray(hit_position + facing_normal * 2e-3f, reflected_direction), scene_snapshot, random_state, bounce_depth + 1, nullptr);
		glm::vec3 refracted_colour(0.0f);
		if (fresnel < 1.0f) {
			refracted_colour = trace_path(make_ray(hit_position - facing_normal * 2e-3f, glm::normalize(refracted_direction)), scene_snapshot, random_state, bounce_depth + 1, nullptr);
			// Tint applied once on way in, so thick and thin glass both keep their colour
			if (entering_glass) refracted_colour *= albedo;
		}
		return glm::mix(refracted_colour, reflected_colour, fresnel);
	}

	// Direct light, soft shadow from a jittered point on sun or moon disc
	glm::vec3 light_direction = frame_settings.key_light_direction;
	if (frame_settings.enable_soft_shadows) {
		glm::vec3 light_tangent, light_bitangent;
		build_tangent_frame(light_direction, light_tangent, light_bitangent);
		float disc_radius = std::sqrt(next_random_unit(random_state)) * std::tan(frame_settings.key_light_angular_radius);
		float disc_angle = next_random_unit(random_state) * 2.0f * pi_value;
		light_direction = glm::normalize(light_direction + (light_tangent * std::cos(disc_angle) + light_bitangent * std::sin(disc_angle)) * disc_radius);
	}
	float light_facing = glm::dot(surface_normal, light_direction);
	glm::vec3 direct_light(0.0f);
	bool sun_reaches_surface = light_facing > 0.0f && !is_occluded(make_ray(offset_origin, light_direction), 400.0f);
	if (sun_reaches_surface) {
		direct_light = frame_settings.key_light_colour * light_facing;
	}

	// Lamp, sampled over a small sphere so its shadows are soft too, same falloff as scene.frag
	if (frame_settings.point_light_colour.x + frame_settings.point_light_colour.y + frame_settings.point_light_colour.z > 0.0f) {
		glm::vec3 jittered_light = frame_settings.point_light_position + 0.06f * glm::vec3(next_random_unit(random_state) - 0.5f, next_random_unit(random_state) - 0.5f, next_random_unit(random_state) - 0.5f);
		glm::vec3 to_point_light = jittered_light - offset_origin;
		float point_distance = glm::length(to_point_light);
		glm::vec3 point_direction = to_point_light / std::max(point_distance, 1e-4f);
		float point_facing = glm::dot(surface_normal, point_direction);
		float range_fade = std::clamp(1.0f - std::pow(point_distance / frame_settings.point_light_range, 4.0f), 0.0f, 1.0f);
		if (point_facing > 0.0f && range_fade > 0.0f && !is_occluded(make_ray(offset_origin, point_direction), point_distance - 0.12f)) {
			direct_light += frame_settings.point_light_colour * point_facing * range_fade * range_fade / (0.3f + 2.0f * point_distance * point_distance);
		}
	}

	// Indirect light, one cosine weighted bounce gives colour bleeding and contact darkening
	glm::vec3 indirect_light = hemisphere_ambient(surface_normal, frame_settings);
	if (frame_settings.enable_diffuse_interreflection && bounce_depth == 0) {
		glm::vec3 normal_tangent, normal_bitangent;
		build_tangent_frame(surface_normal, normal_tangent, normal_bitangent);
		float radius_sample = std::sqrt(next_random_unit(random_state));
		float angle_sample = next_random_unit(random_state) * 2.0f * pi_value;
		glm::vec3 bounce_direction = glm::normalize(normal_tangent * (radius_sample * std::cos(angle_sample))
			+ normal_bitangent * (radius_sample * std::sin(angle_sample))
			+ surface_normal * std::sqrt(std::max(0.0f, 1.0f - radius_sample * radius_sample)));
		RayHit bounce_hit;
		TracerRay bounce_ray = make_ray(offset_origin, bounce_direction);
		if (find_closest_hit(bounce_ray, 60.0f, bounce_hit)) {
			// Bounce surface shaded cheaply: its own sun light with hard shadow plus ambient
			const TracerTriangle &bounce_triangle = *bounce_hit.triangle;
			const TracerMaterial &bounce_material = scene_snapshot.materials[std::min<size_t>(bounce_triangle.material_index, scene_snapshot.materials.size() - 1)];
			glm::vec3 bounce_normal = bounce_triangle.face_normal;
			if (glm::dot(bounce_normal, bounce_direction) > 0.0f) bounce_normal = -bounce_normal;
			float bounce_weight_a = 1.0f - bounce_hit.barycentric_u - bounce_hit.barycentric_v;
			glm::vec2 bounce_uv = bounce_triangle.uv_a * bounce_weight_a + bounce_triangle.uv_b * bounce_hit.barycentric_u + bounce_triangle.uv_c * bounce_hit.barycentric_v;
			glm::vec3 bounce_albedo = bounce_triangle.albedo_tint;
			if (bounce_material.albedo_image) bounce_albedo *= bounce_material.albedo_image->sample_linear_repeat(bounce_uv);
			glm::vec3 bounce_position = bounce_ray.origin + bounce_direction * bounce_hit.distance + bounce_normal * 2e-3f;
			float bounce_light_facing = glm::dot(bounce_normal, frame_settings.key_light_direction);
			glm::vec3 bounce_direct(0.0f);
			if (bounce_light_facing > 0.0f && !is_occluded(make_ray(bounce_position, frame_settings.key_light_direction), 400.0f)) {
				bounce_direct = frame_settings.key_light_colour * bounce_light_facing;
			}
			indirect_light = bounce_albedo * (bounce_direct + hemisphere_ambient(bounce_normal, frame_settings) + glm::vec3(bounce_material.emissive_strength));
		} else {
			indirect_light = hemisphere_ambient(bounce_direction, frame_settings);
		}
	}

	glm::vec3 surface_colour = albedo * (direct_light + indirect_light) + albedo * material.emissive_strength;

	// Open water mixes like raster water: fixed share of reflection along rippled normal
	if (material.is_open_water && bounce_depth < 2) {
		glm::vec2 water_xz(hit_position.x, hit_position.z);
		float view_distance = glm::length(hit_position - frame_settings.camera_position);
		glm::vec3 rippled_normal = water_ripple_normal(water_xz, view_distance, frame_settings);
		glm::vec3 reflected_direction = glm::reflect(ray.direction, rippled_normal);
		reflected_direction.y = std::fabs(reflected_direction.y);
		glm::vec3 reflected_colour = trace_path(make_ray(offset_origin, reflected_direction), scene_snapshot, random_state, bounce_depth + 1, nullptr);
		surface_colour = glm::mix(surface_colour, reflected_colour, frame_settings.water_reflectivity);
		// Glint only where sun reaches, same as shadow factor in raster
		if (sun_reaches_surface) {
			surface_colour += frame_settings.celestial_colour * 0.14f * water_glint(water_xz, view_distance, frame_settings);
		}
	} else if (frame_settings.enable_mirror_reflection && material.mirror_reflectivity > 0.0f && bounce_depth < 2) {
	// Mirror reflection with Schlick Fresnel, recursion capped at two bounces
		float view_cosine = std::max(0.0f, glm::dot(-ray.direction, surface_normal));
		float fresnel_term = material.mirror_reflectivity + (1.0f - material.mirror_reflectivity) * std::pow(1.0f - view_cosine, 5.0f);
		glm::vec3 reflected_direction = glm::reflect(ray.direction, surface_normal);
		glm::vec3 reflected_colour = trace_path(make_ray(offset_origin, reflected_direction), scene_snapshot, random_state, bounce_depth + 1, nullptr);
		surface_colour = glm::mix(surface_colour, reflected_colour, std::clamp(fresnel_term, 0.0f, 1.0f));
	}

	// Trail marks on ground, applied last like multiply pass on screen
	if (hit_triangle.material_index == frame_settings.ground_material_index) surface_colour *= trail_tint_at(hit_position, frame_settings);

	// Fog matches composite.frag for camera rays
	if (primary_surface && frame_settings.fog_density > 0.0f) {
		float fog_amount = 1.0f - std::exp(-std::pow(frame_settings.fog_density * closest_hit.distance, 2.0f));
		surface_colour = glm::mix(surface_colour, frame_settings.fog_colour, fog_amount);
		// Albedo only tints share of light that gets through fog
		primary_surface->albedo *= 1.0f - fog_amount;
		primary_surface->fog_light = frame_settings.fog_colour * fog_amount;
	}
	return surface_colour;
}

void CpuRayTracer::trace_rows(int first_row_index, int row_step, const TracerSceneSnapshot &scene_snapshot, uint32_t frame_seed)
{
	const TracerFrameSettings &frame_settings = scene_snapshot.frame_settings;
	for (int row_index = first_row_index; row_index < height; row_index += row_step) {
		for (int column_index = 0; column_index < width; ++column_index) {
			uint32_t random_state = hash_unsigned_32(static_cast<uint32_t>(row_index * width + column_index) * 9781U + frame_seed * 6271U) | 1U;
			// Sub pixel jitter gives free anti aliasing as samples pile up
			float jitter_x = next_random_unit(random_state);
			float jitter_y = next_random_unit(random_state);
			glm::vec2 ndc((column_index + jitter_x) / width * 2.0f - 1.0f, (row_index + jitter_y) / height * 2.0f - 1.0f);
			glm::vec4 far_point = frame_settings.inverse_view_projection * glm::vec4(ndc, 1.0f, 1.0f);
			glm::vec3 ray_direction = glm::normalize(glm::vec3(far_point) / far_point.w - frame_settings.camera_position);
			size_t pixel_index = static_cast<size_t>(row_index) * width + column_index;
			PrimarySurface sampled_surface;
			glm::vec3 sample_colour = trace_path(make_ray(frame_settings.camera_position, ray_direction), scene_snapshot, random_state, 0, &sampled_surface);
			glm::vec3 &pixel_mean = accumulation_sums[pixel_index];
			uint16_t &pixel_count = pixel_sample_counts[pixel_index];
			PrimarySurface &stored_surface = primary_surfaces[pixel_index];
			if (reproject_this_frame) {
				pixel_count = 0;
				// Where this pixel's surface sat on screen last frame, history counts only if depth agrees there
				if (sampled_surface.has_hit && !sampled_surface.is_mirror) {
					glm::vec3 surface_position = frame_settings.camera_position + ray_direction * sampled_surface.distance;
					glm::vec4 history_clip = history_view_projection * glm::vec4(surface_position, 1.0f);
					if (history_clip.w > 1e-4f) {
						glm::vec2 history_ndc = glm::vec2(history_clip) / history_clip.w;
						int history_column = static_cast<int>((history_ndc.x * 0.5f + 0.5f) * width);
						int history_row = static_cast<int>((history_ndc.y * 0.5f + 0.5f) * height);
						if (history_column >= 0 && history_column < width && history_row >= 0 && history_row < height) {
							size_t history_index = static_cast<size_t>(history_row) * width + history_column;
							float expected_distance = glm::length(surface_position - history_camera_position);
							float stored_distance = history_distances[history_index];
							if (stored_distance > 0.0f && std::fabs(stored_distance - expected_distance) < 0.05f * expected_distance + 0.05f) {
								pixel_mean = history_means[history_index];
								// History capped, so lighting that changed with move still catches up quickly
								pixel_count = std::min<uint16_t>(history_counts[history_index], 8);
							}
						}
					}
				}
			}
			// Albedo averaged like colour, so denoise divides by matching value
			glm::vec3 previous_albedo = stored_surface.albedo;
			glm::vec3 previous_fog_light = stored_surface.fog_light;
			float sample_weight = 1.0f / std::min(static_cast<int>(pixel_count) + 1, maximum_effective_samples);
			stored_surface = sampled_surface;
			stored_surface.albedo = pixel_count == 0 ? sampled_surface.albedo : previous_albedo + (sampled_surface.albedo - previous_albedo) * sample_weight;
			stored_surface.fog_light = pixel_count == 0 ? sampled_surface.fog_light : previous_fog_light + (sampled_surface.fog_light - previous_fog_light) * sample_weight;
			// Clamp fireflies from tiny bright sources
			sample_colour = glm::min(sample_colour, glm::vec3(40.0f));
			// A bad sample would stay in running mean for ever, so it is dropped
			if (!std::isfinite(sample_colour.r + sample_colour.g + sample_colour.b)) sample_colour = pixel_count > 0 ? pixel_mean : glm::vec3(0.0f);
			// Running mean, weight floor of 1/64 lets moving objects fade instead of smearing forever
			if (pixel_count == 0) pixel_mean = sample_colour;
			else pixel_mean += (sample_colour - pixel_mean) * sample_weight;
			if (pixel_count < 60000) pixel_count++;
		}
	}
}

void CpuRayTracer::worker_loop(int worker_index)
{
	uint64_t seen_generation = 0;
	while (true) {
		const TracerSceneSnapshot *frame_snapshot = nullptr;
		uint32_t frame_seed = 0;
		{
			std::unique_lock<std::mutex> worker_lock(worker_mutex);
			worker_start_signal.wait(worker_lock, [&] { return worker_generation != seen_generation; });
			seen_generation = worker_generation;
			// Only stop decides this, after tracer thread has finished its last frame, so no frame is left waiting
			if (workers_shutting_down) return;
			frame_snapshot = worker_snapshot;
			frame_seed = worker_frame_seed;
		}
		trace_rows(worker_index, worker_thread_count, *frame_snapshot, frame_seed);
		{
			std::lock_guard<std::mutex> worker_lock(worker_mutex);
			workers_still_busy--;
		}
		worker_done_signal.notify_one();
	}
}

void CpuRayTracer::run_workers_for_frame(const TracerSceneSnapshot &scene_snapshot, uint32_t frame_seed)
{
	{
		std::lock_guard<std::mutex> worker_lock(worker_mutex);
		worker_snapshot = &scene_snapshot;
		worker_frame_seed = frame_seed;
		workers_still_busy = worker_thread_count;
		worker_generation++;
	}
	worker_start_signal.notify_all();
	std::unique_lock<std::mutex> worker_lock(worker_mutex);
	worker_done_signal.wait(worker_lock, [&] { return workers_still_busy == 0; });
}

void CpuRayTracer::tracer_loop()
{
	std::shared_ptr<TracerSceneSnapshot> active_snapshot;
	uint32_t frame_counter = 0;
	auto last_measure_time = std::chrono::steady_clock::now();
	int frames_since_measure = 0;

	while (keep_running) {
		bool restart_now = false;
		{
			std::unique_lock<std::mutex> snapshot_lock(snapshot_mutex);
			// Sleep until there is something to trace
			snapshot_ready_signal.wait(snapshot_lock, [&] { return !keep_running || pending_snapshot || active_snapshot; });
			if (!keep_running) break;
			if (pending_snapshot) {
				active_snapshot = std::move(pending_snapshot);
				pending_snapshot.reset();
			}
			restart_now = pending_restart;
			pending_restart = false;
			if (pending_width != width || pending_height != height) {
				width = pending_width;
				height = pending_height;
				restart_now = true;
			}
		}
		if (!active_snapshot) continue;
		if (is_paused) {
			std::this_thread::sleep_for(std::chrono::milliseconds(30));
			continue;
		}

		// Static BVH rebuilds only when streamed geometry changed
		if (active_snapshot->static_geometry_version != built_static_version) {
			static_hierarchy.build(active_snapshot->static_triangles ? *active_snapshot->static_triangles : std::vector<TracerTriangle>());
			built_static_version = active_snapshot->static_geometry_version;
			static_triangle_total = static_hierarchy.triangle_count();
			restart_now = true;
		}
		dynamic_hierarchy.build(active_snapshot->dynamic_triangles);
		build_trail_mark_grid(active_snapshot->frame_settings);
		light_blocking_by_material.clear();
		for (const TracerMaterial &material : active_snapshot->materials) light_blocking_by_material.push_back(material.casts_shadow ? 1 : 0);

		bool size_changed = accumulation_sums.size() != static_cast<size_t>(width) * height;
		if (size_changed) {
			accumulation_sums.assign(static_cast<size_t>(width) * height, glm::vec3(0.0f));
			primary_surfaces.assign(static_cast<size_t>(width) * height, PrimarySurface());
			pixel_sample_counts.assign(static_cast<size_t>(width) * height, 0);
			history_valid = false;
			accumulated_sample_count = 0;
		} else if (restart_now) {
			// Camera or geometry moved: each pixel starts again from what it showed last frame, found by reprojection
			std::fill(pixel_sample_counts.begin(), pixel_sample_counts.end(), static_cast<uint16_t>(0));
			reproject_this_frame = history_valid;
			accumulated_sample_count = 0;
		}
		// Rows are interleaved across workers so each gets a fair share of sky and ground
		frame_counter++;
		run_workers_for_frame(*active_snapshot, frame_counter);
		accumulated_sample_count++;
		reproject_this_frame = false;
		// Keep this frame as history for next camera move
		history_means = accumulation_sums;
		history_counts = pixel_sample_counts;
		history_distances.resize(primary_surfaces.size());
		for (size_t pixel_index = 0; pixel_index < primary_surfaces.size(); ++pixel_index) {
			history_distances[pixel_index] = primary_surfaces[pixel_index].has_hit && !primary_surfaces[pixel_index].is_mirror ? primary_surfaces[pixel_index].distance : -1.0f;
		}
		history_view_projection = glm::inverse(active_snapshot->frame_settings.inverse_view_projection);
		history_camera_position = active_snapshot->frame_settings.camera_position;
		history_valid = true;

		{
			std::lock_guard<std::mutex> output_lock(output_mutex);
			if (denoise_enabled) {
				denoise_into(finished_pixels);
			} else {
				finished_pixels = accumulation_sums;
			}
			finished_samples_per_pixel = accumulated_sample_count;
			finished_width = width;
			finished_height = height;
			has_unread_image = true;
		}

		frames_since_measure++;
		auto now_time = std::chrono::steady_clock::now();
		float elapsed_seconds = std::chrono::duration<float>(now_time - last_measure_time).count();
		if (elapsed_seconds > 1.0f) {
			measured_frames_per_second = frames_since_measure / elapsed_seconds;
			frames_since_measure = 0;
			last_measure_time = now_time;
		}
	}
}

// Joint bilateral filter on irradiance: divide out albedo, blur where normal and depth agree, multiply albedo back
// Texture detail survives because albedo is put back after blurring
void CpuRayTracer::denoise_into(std::vector<glm::vec3> &output_pixels) const
{
	output_pixels.resize(accumulation_sums.size());
	const int filter_radius = 2;
	for (int row_index = 0; row_index < height; ++row_index) {
		for (int column_index = 0; column_index < width; ++column_index) {
			size_t centre_index = static_cast<size_t>(row_index) * width + column_index;
			const PrimarySurface &centre_surface = primary_surfaces[centre_index];
			if (!centre_surface.has_hit || centre_surface.is_mirror) {
				output_pixels[centre_index] = accumulation_sums[centre_index];
				continue;
			}
			glm::vec3 centre_albedo = glm::max(centre_surface.albedo, glm::vec3(0.03f));
			glm::vec3 irradiance_sum(0.0f);
			float weight_sum = 0.0f;
			for (int offset_y = -filter_radius; offset_y <= filter_radius; ++offset_y) {
				int sample_row = row_index + offset_y;
				if (sample_row < 0 || sample_row >= height) continue;
				for (int offset_x = -filter_radius; offset_x <= filter_radius; ++offset_x) {
					int sample_column = column_index + offset_x;
					if (sample_column < 0 || sample_column >= width) continue;
					size_t sample_index = static_cast<size_t>(sample_row) * width + sample_column;
					const PrimarySurface &sample_surface = primary_surfaces[sample_index];
					if (!sample_surface.has_hit || sample_surface.is_mirror) continue;
					float normal_agreement = std::max(0.0f, glm::dot(centre_surface.normal, sample_surface.normal));
					float normal_weight = std::pow(normal_agreement, 32.0f);
					float depth_gap = std::fabs(centre_surface.distance - sample_surface.distance) / (0.04f * centre_surface.distance + 0.02f);
					float spatial_weight = std::exp(-static_cast<float>(offset_x * offset_x + offset_y * offset_y) / 4.5f);
					float sample_weight = spatial_weight * normal_weight * std::exp(-depth_gap);
					glm::vec3 sample_albedo = glm::max(sample_surface.albedo, glm::vec3(0.03f));
					irradiance_sum += glm::max(accumulation_sums[sample_index] - sample_surface.fog_light, glm::vec3(0.0f)) / sample_albedo * sample_weight;
					weight_sum += sample_weight;
				}
			}
			output_pixels[centre_index] = weight_sum > 0.0f ? irradiance_sum / weight_sum * centre_albedo + centre_surface.fog_light : accumulation_sums[centre_index];
		}
	}
}
