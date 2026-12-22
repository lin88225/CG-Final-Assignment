#include "footstep_player.h"

#include <miniaudio.h>

#include <algorithm>
#include <cmath>
#include <iostream>

namespace {

void audio_callback(ma_device *device, void *output_buffer, const void *, ma_uint32 frame_count)
{
	static_cast<FootstepPlayer *>(device->pUserData)->mix_into(static_cast<float *>(output_buffer), frame_count);
}

}

FootstepPlayer::FootstepPlayer() = default;

FootstepPlayer::~FootstepPlayer()
{
	release();
}

bool FootstepPlayer::initialise()
{
	for (FootstepSurface surface : { FootstepSurface::wooden_floor, FootstepSurface::sand, FootstepSurface::snow,
			FootstepSurface::flowers, FootstepSurface::shin_deep_water, FootstepSurface::stone }) {
		for (int variation_index = 0; variation_index < variations_per_surface; ++variation_index) {
			sound_bank[surface].push_back(synthesise_footstep(surface, static_cast<uint32_t>(variation_index)));
		}
	}

	ma_device_config device_config = ma_device_config_init(ma_device_type_playback);
	device_config.playback.format = ma_format_f32;
	device_config.playback.channels = 2;
	device_config.sampleRate = footstep_sample_rate;
	// Small buffers keep sound close to the frame that asked for it
	device_config.performanceProfile = ma_performance_profile_low_latency;
	device_config.periodSizeInFrames = 256;
	device_config.periods = 2;
	device_config.dataCallback = audio_callback;
	device_config.pUserData = this;
	output_device = std::make_unique<ma_device>();
	if (ma_device_init(nullptr, &device_config, output_device.get()) != MA_SUCCESS) {
		std::cout << "No audio device, footsteps stay silent" << std::endl;
		output_device.reset();
		return false;
	}
	if (ma_device_start(output_device.get()) != MA_SUCCESS) {
		std::cout << "Audio device would not start, footsteps stay silent" << std::endl;
		ma_device_uninit(output_device.get());
		output_device.reset();
		return false;
	}
	device_running = true;
	return true;
}

void FootstepPlayer::release()
{
	if (output_device) {
		ma_device_uninit(output_device.get());
		output_device.reset();
	}
	device_running = false;
}

void FootstepPlayer::play_step(FootstepSurface surface, float volume, float playback_rate, float stereo_pan)
{
	if (!device_running || is_muted) return;
	const auto bank_entry = sound_bank.find(surface);
	// Surfaces without sounds, such as silent, play nothing
	if (bank_entry == sound_bank.end() || bank_entry->second.empty()) return;
	const std::vector<std::vector<float>> &surface_sounds = bank_entry->second;
	// Steps cycle through variations in a shuffled order, never same sound twice in a row
	step_counter++;
	const std::vector<float> &chosen_sound = surface_sounds[(step_counter * 7U + (step_counter >> 2)) % surface_sounds.size()];
	std::lock_guard<std::mutex> voice_lock(voice_mutex);
	ActiveVoice *free_voice = nullptr;
	for (ActiveVoice &voice : voices) {
		if (!voice.samples) { free_voice = &voice; break; }
	}
	// All voices busy: oldest sound is furthest through, it gives way
	if (!free_voice) {
		free_voice = &*std::max_element(voices.begin(), voices.end(), [](const ActiveVoice &first, const ActiveVoice &second) {
			return first.read_position < second.read_position;
		});
	}
	free_voice->samples = &chosen_sound;
	free_voice->read_position = 0.0;
	free_voice->playback_rate = playback_rate;
	// Equal power pan, so a step sounds just as loud at either side
	float pan_angle = (std::clamp(stereo_pan, -1.0f, 1.0f) + 1.0f) * 0.785398f;
	free_voice->left_gain = volume * std::cos(pan_angle);
	free_voice->right_gain = volume * std::sin(pan_angle);
}

void FootstepPlayer::mix_into(float *interleaved_stereo_output, unsigned int frame_count)
{
	std::fill(interleaved_stereo_output, interleaved_stereo_output + frame_count * 2, 0.0f);
	std::lock_guard<std::mutex> voice_lock(voice_mutex);
	for (ActiveVoice &voice : voices) {
		if (!voice.samples) continue;
		const std::vector<float> &samples = *voice.samples;
		for (unsigned int frame_index = 0; frame_index < frame_count; ++frame_index) {
			size_t sample_index = static_cast<size_t>(voice.read_position);
			if (sample_index + 1 >= samples.size()) {
				voice.samples = nullptr;
				break;
			}
			// Linear interpolation lets playback rate shift pitch for walk and run
			float blend = static_cast<float>(voice.read_position - sample_index);
			float sample_value = samples[sample_index] + (samples[sample_index + 1] - samples[sample_index]) * blend;
			interleaved_stereo_output[frame_index * 2] += sample_value * voice.left_gain;
			interleaved_stereo_output[frame_index * 2 + 1] += sample_value * voice.right_gain;
			voice.read_position += voice.playback_rate;
		}
	}
	// Soft limit, many overlapping splashes never clip harshly
	for (unsigned int value_index = 0; value_index < frame_count * 2; ++value_index) {
		interleaved_stereo_output[value_index] = std::tanh(interleaved_stereo_output[value_index]);
	}
}
