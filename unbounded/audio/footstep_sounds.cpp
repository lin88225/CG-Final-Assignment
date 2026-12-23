#include "footstep_sounds.h"

#include <core/resource_paths.h>

#include <miniaudio.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

namespace {

// Loudest sample of each surface, so surfaces sit at sensible loudness next to each other
float target_peak_for(FootstepSurface surface)
{
	switch (surface) {
	case FootstepSurface::wooden_floor: return 0.45f;
	case FootstepSurface::sand: return 0.4f;
	case FootstepSurface::snow: return 0.45f;
	case FootstepSurface::flowers: return 0.3f;
	case FootstepSurface::shin_deep_water: return 0.5f;
	case FootstepSurface::stone: return 0.5f;
	case FootstepSurface::silent: break;
	}
	return 0.5f;
}

// Reads one sound file in any format miniaudio decodes, as mono floats at game rate
bool load_sound_file(const std::string &relative_path, std::vector<float> &samples)
{
	if (!resource_exists(relative_path)) return false;
	ma_decoder_config decoder_config = ma_decoder_config_init(ma_format_f32, 1, footstep_sample_rate);
	ma_uint64 frame_count = 0;
	void *decoded_frames = nullptr;
	if (ma_decode_file(resolve_resource_path(relative_path).c_str(), &decoder_config, &frame_count, &decoded_frames) != MA_SUCCESS) {
		std::cerr << "Could not read " << relative_path << std::endl;
		return false;
	}
	const float *decoded_samples = static_cast<const float *>(decoded_frames);
	samples.assign(decoded_samples, decoded_samples + frame_count);
	ma_free(decoded_frames, nullptr);
	return !samples.empty();
}

}

const char *footstep_surface_name(FootstepSurface surface)
{
	switch (surface) {
	case FootstepSurface::wooden_floor: return "wood";
	case FootstepSurface::sand: return "sand";
	case FootstepSurface::snow: return "snow";
	case FootstepSurface::flowers: return "flowers";
	case FootstepSurface::shin_deep_water: return "water";
	case FootstepSurface::stone: return "stone";
	case FootstepSurface::silent: break;
	}
	return "";
}

std::vector<std::vector<float>> load_footstep_sounds(FootstepSurface surface)
{
	std::vector<std::vector<float>> sounds;
	std::string surface_name = footstep_surface_name(surface);
	if (surface_name.empty()) return sounds;
	for (int variation_number = 1; ; ++variation_number) {
		std::vector<float> samples;
		if (!load_sound_file("sounds/" + surface_name + "_" + std::to_string(variation_number) + ".wav", samples)) break;
		float largest_magnitude = 0.0f;
		for (float sample_value : samples) largest_magnitude = std::max(largest_magnitude, std::fabs(sample_value));
		if (largest_magnitude > 0.0f) {
			float peak_scale = target_peak_for(surface) / largest_magnitude;
			for (float &sample_value : samples) sample_value *= peak_scale;
		}
		// Short fade at end so a cut tail never clicks
		int fade_length = std::min(static_cast<int>(samples.size()), static_cast<int>(0.01f * footstep_sample_rate));
		for (int offset = 0; offset < fade_length; ++offset) {
			samples[samples.size() - 1 - offset] *= static_cast<float>(offset) / fade_length;
		}
		sounds.push_back(std::move(samples));
	}
	if (sounds.empty()) std::cerr << "No sounds/" << surface_name << "_1.wav, so that ground stays silent" << std::endl;
	return sounds;
}
