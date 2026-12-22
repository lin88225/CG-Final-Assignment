#ifndef CPU_RAY_TRACER_H
#define CPU_RAY_TRACER_H

#include "bounding_volume_hierarchy.h"
#include "tracer_scene.h"

#include <glm/glm.hpp>

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

// Runs on its own thread so raster frame rate never waits for tracing
// Main thread posts scene snapshots, tracer accumulates samples while camera holds still
class CpuRayTracer {
public:
	void start(int new_image_width, int new_image_height);
	void stop();

	// Latest snapshot replaces any older one not yet traced
	void submit_snapshot(std::shared_ptr<TracerSceneSnapshot> scene_snapshot, bool restart_accumulation);
	// Copies newest finished image if one is ready, returns false otherwise
	// Size comes with image, so a resize on tracer thread never mismatches pixels read here
	// Optional extras describe the camera of this same image, so it can be warped to a newer camera while it is on screen
	// Distances are metres from camera to first hit per pixel, negative where the ray missed
	bool take_finished_image(std::vector<glm::vec3> &output_pixels, int &samples_per_pixel, int &image_width_out, int &image_height_out,
		std::vector<float> *output_distances = nullptr, glm::mat4 *output_view_projection = nullptr, glm::vec3 *output_camera_position = nullptr);
	void resize(int new_image_width, int new_image_height);
	// Drops old snapshot, history and unread image so a new world never shows ghost of last one
	void forget_everything();

	void set_denoise_enabled(bool enabled) { denoise_enabled = enabled; }
	// Paused tracer sleeps instead of burning CPU when tracing is switched off
	void set_paused(bool paused) { is_paused = paused; }
	bool is_denoise_enabled() const { return denoise_enabled.load(); }

	float traced_frames_per_second() const { return measured_frames_per_second.load(); }
	int worker_count() const { return worker_thread_count; }
	size_t static_triangle_count() const { return static_triangle_total.load(); }

private:
	void tracer_loop();
	void trace_rows(int first_row_index, int row_step, const TracerSceneSnapshot &scene_snapshot, uint32_t frame_seed);
	// Workers live as long as tracer, each frame wakes them instead of starting new threads
	void worker_loop(int worker_index);
	void run_workers_for_frame(const TracerSceneSnapshot &scene_snapshot, uint32_t frame_seed);
	// First surface a camera ray meets, used to guide denoise filter
	struct PrimarySurface {
		glm::vec3 albedo = glm::vec3(1.0f);
		glm::vec3 normal = glm::vec3(0.0f);
		float distance = 0.0f;
		// Fog light added on top of surface, kept apart so denoise never divides it by albedo
		glm::vec3 fog_light = glm::vec3(0.0f);
		bool has_hit = false;
		bool is_mirror = false;
	};
	glm::vec3 trace_path(TracerRay ray, const TracerSceneSnapshot &scene_snapshot, uint32_t &random_state, int bounce_depth, PrimarySurface *primary_surface) const;
	void denoise_into(std::vector<glm::vec3> &output_pixels) const;
	bool find_closest_hit(const TracerRay &ray, float maximum_distance, RayHit &closest_hit) const;
	bool is_occluded(const TracerRay &ray, float maximum_distance) const;
	// Multiplier trail marks put on ground at a point, white where there are none
	glm::vec3 trail_tint_at(glm::vec3 position, const TracerFrameSettings &frame_settings) const;
	void build_trail_mark_grid(const TracerFrameSettings &frame_settings);

	int finished_width = 0;
	int finished_height = 0;
	int width = 0;
	int height = 0;
	int worker_thread_count = 1;

	BoundingVolumeHierarchy static_hierarchy;
	BoundingVolumeHierarchy dynamic_hierarchy;
	uint64_t built_static_version = 0;

	// Holds running mean of all samples so far for each pixel
	std::vector<glm::vec3> accumulation_sums;
	// Samples behind each pixel's mean, can differ per pixel once history is reprojected
	std::vector<uint16_t> pixel_sample_counts;
	// Last frame's result, where camera stood and how far each pixel's first hit was, used to reproject after a camera move
	std::vector<glm::vec3> history_means;
	std::vector<uint16_t> history_counts;
	std::vector<float> history_distances;
	glm::mat4 history_view_projection = glm::mat4(1.0f);
	glm::vec3 history_camera_position = glm::vec3(0.0f);
	bool history_valid = false;
	// True for frame after a camera move: pixels start from reprojected history instead of zero
	bool reproject_this_frame = false;
	std::vector<PrimarySurface> primary_surfaces;
	std::vector<uint8_t> light_blocking_by_material;
	// Trail marks sorted into 2 m cells, so a ground hit checks only marks nearby
	std::unordered_map<int64_t, std::vector<uint32_t>> trail_mark_grid;
	std::atomic<bool> denoise_enabled{ true };
	std::atomic<bool> is_paused{ false };
	int accumulated_sample_count = 0;

	std::vector<std::thread> worker_threads;
	std::mutex worker_mutex;
	std::condition_variable worker_start_signal;
	std::condition_variable worker_done_signal;
	uint64_t worker_generation = 0;
	bool workers_shutting_down = false;
	int workers_still_busy = 0;
	const TracerSceneSnapshot *worker_snapshot = nullptr;
	uint32_t worker_frame_seed = 0;

	std::thread tracer_thread;
	std::atomic<bool> keep_running{ false };
	std::mutex snapshot_mutex;
	std::condition_variable snapshot_ready_signal;
	std::shared_ptr<TracerSceneSnapshot> pending_snapshot;
	bool pending_restart = true;
	int pending_width = 0;
	int pending_height = 0;

	std::mutex output_mutex;
	std::vector<glm::vec3> finished_pixels;
	std::vector<float> finished_distances;
	glm::mat4 finished_view_projection = glm::mat4(1.0f);
	glm::vec3 finished_camera_position = glm::vec3(0.0f);
	int finished_samples_per_pixel = 0;
	bool has_unread_image = false;
	// Counts calls to forget_everything, tracer thread compares it with last value it acted on
	std::atomic<uint64_t> forget_count{ 0 };
	uint64_t handled_forget_count = 0;

	std::atomic<float> measured_frames_per_second{ 0.0f };
	std::atomic<size_t> static_triangle_total{ 0 };
};

#endif
