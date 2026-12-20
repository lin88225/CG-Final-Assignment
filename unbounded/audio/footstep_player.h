#ifndef FOOTSTEP_PLAYER_H
#define FOOTSTEP_PLAYER_H

#include "footstep_sounds.h"

#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

struct ma_device;

// Plays footstep sounds through default output with miniaudio, mixing a few overlapping steps
// If there is no sound device (a lab machine without speakers, a headless run), it stays silent and game carries on
class FootstepPlayer {
public:
	// Defined where ma_device is complete, header only sees its name
	FootstepPlayer();
	~FootstepPlayer();
	bool initialise();
	void release();

	// Starts one step. Pan puts left foot slightly left and right foot slightly right
	void play_step(FootstepSurface surface, float volume, float playback_rate, float stereo_pan);
	void set_muted(bool muted) { is_muted = muted; }
	bool muted() const { return is_muted.load(); }
	bool has_device() const { return device_running; }

	// Called on audio thread by miniaudio, public only so C callback can reach it
	void mix_into(float *interleaved_stereo_output, unsigned int frame_count);

private:
	struct ActiveVoice {
		const std::vector<float> *samples = nullptr;
		double read_position = 0.0;
		float playback_rate = 1.0f;
		float left_gain = 0.0f;
		float right_gain = 0.0f;
	};

	static const int variations_per_surface = 6;
	static const int voice_limit = 8;
	// Every surface synthesised up front, a step only picks one, nothing is built on audio thread
	std::map<FootstepSurface, std::vector<std::vector<float>>> sound_bank;
	std::array<ActiveVoice, voice_limit> voices;
	std::mutex voice_mutex;
	std::unique_ptr<ma_device> output_device;
	bool device_running = false;
	std::atomic<bool> is_muted{ false };
	uint32_t step_counter = 0;
};

#endif
