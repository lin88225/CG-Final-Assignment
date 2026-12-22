#include "footstep_sounds.h"

#include <core/hash_noise.h>

#include <algorithm>
#include <cmath>

namespace {

const float two_pi = 6.2831853f;

// One pole filter, cheap and good enough to shape noise into sand, snow or water
struct OnePoleFilter {
	float smoothing = 0.0f;
	float state = 0.0f;
	void set_cutoff(float cutoff_hertz)
	{
		smoothing = 1.0f - std::exp(-two_pi * cutoff_hertz / footstep_sample_rate);
	}
	float low_pass(float input_sample)
	{
		state += smoothing * (input_sample - state);
		return state;
	}
	float high_pass(float input_sample)
	{
		return input_sample - low_pass(input_sample);
	}
};

int seconds_to_samples(float duration_seconds)
{
	return static_cast<int>(duration_seconds * footstep_sample_rate);
}

// Fast rise then exponential fall, value at time in seconds
float attack_decay_envelope(float time_seconds, float attack_seconds, float decay_seconds)
{
	if (time_seconds < 0.0f) return 0.0f;
	if (time_seconds < attack_seconds) return time_seconds / attack_seconds;
	return std::exp(-(time_seconds - attack_seconds) / decay_seconds);
}

// Adds a short decaying sine, used for wood knocks and water bubbles. Pitch can glide up or down
void add_sine_blip(std::vector<float> &samples, float start_seconds, float start_hertz, float end_hertz, float decay_seconds, float amplitude)
{
	int start_index = seconds_to_samples(start_seconds);
	int blip_length = seconds_to_samples(decay_seconds * 5.0f);
	float phase = 0.0f;
	for (int offset = 0; offset < blip_length && start_index + offset < static_cast<int>(samples.size()); ++offset) {
		float time_seconds = static_cast<float>(offset) / footstep_sample_rate;
		float glide_amount = std::min(1.0f, time_seconds / (decay_seconds * 3.0f));
		float frequency = start_hertz + (end_hertz - start_hertz) * glide_amount;
		phase += two_pi * frequency / footstep_sample_rate;
		samples[start_index + offset] += amplitude * std::sin(phase) * attack_decay_envelope(time_seconds, 0.002f, decay_seconds);
	}
}

// Old floorboard with low knock, soft heel tap and a rare faint settle of wood
void build_wooden_floor(std::vector<float> &samples, SeededRandom &random_source)
{
	samples.assign(seconds_to_samples(0.3f), 0.0f);
	float knock_hertz = random_source.next_range(90.0f, 120.0f);
	add_sine_blip(samples, 0.0f, knock_hertz * 1.25f, knock_hertz, 0.04f, 0.7f);
	add_sine_blip(samples, 0.0f, knock_hertz * 2.2f, knock_hertz * 2.0f, 0.018f, 0.18f);
	// Dull noise body under knock, so it sounds like a boot on a board and not a pure tone
	OnePoleFilter body_filter, body_filter_second;
	body_filter.set_cutoff(700.0f);
	body_filter_second.smoothing = body_filter.smoothing;
	for (int sample_index = 0; sample_index < seconds_to_samples(0.08f); ++sample_index) {
		float time_seconds = static_cast<float>(sample_index) / footstep_sample_rate;
		samples[sample_index] += 0.5f * body_filter_second.low_pass(body_filter.low_pass(random_source.next_range(-1.0f, 1.0f))) * attack_decay_envelope(time_seconds, 0.002f, 0.02f);
	}
	// Faint settle of wood, soft pitch glide and no harsh edge
	if (random_source.next_unit_float() < 0.12f) {
		float settle_hertz = random_source.next_range(170.0f, 260.0f);
		float phase = 0.0f;
		int settle_start = seconds_to_samples(0.04f);
		for (int sample_index = settle_start; sample_index < static_cast<int>(samples.size()); ++sample_index) {
			float time_seconds = static_cast<float>(sample_index - settle_start) / footstep_sample_rate;
			phase += two_pi * settle_hertz * (1.0f - 0.2f * time_seconds) / footstep_sample_rate;
			float swell = std::sin(3.14159f * std::min(1.0f, time_seconds / 0.2f));
			samples[sample_index] += 0.05f * (std::sin(phase) + 0.3f * std::sin(2.0f * phase)) * swell;
		}
	}
}

// Sand: soft grainy hiss, heel then toe a moment later
void build_sand(std::vector<float> &samples, SeededRandom &random_source)
{
	samples.assign(seconds_to_samples(0.3f), 0.0f);
	OnePoleFilter grain_filter, grain_filter_second;
	grain_filter.set_cutoff(random_source.next_range(1400.0f, 2200.0f));
	grain_filter_second.smoothing = grain_filter.smoothing;
	float toe_delay = random_source.next_range(0.06f, 0.09f);
	for (int sample_index = 0; sample_index < static_cast<int>(samples.size()); ++sample_index) {
		float time_seconds = static_cast<float>(sample_index) / footstep_sample_rate;
		float envelope = attack_decay_envelope(time_seconds, 0.015f, 0.05f) + 0.6f * attack_decay_envelope(time_seconds - toe_delay, 0.012f, 0.04f);
		// Sparse louder grains give crunch, steady noise gives hiss
		float grain_burst = random_source.next_unit_float() < 0.02f ? random_source.next_range(-3.0f, 3.0f) : 0.0f;
		// Two passes through filter, steeper roll off keeps sand soft instead of hissy
		samples[sample_index] = grain_filter_second.low_pass(grain_filter.low_pass(random_source.next_range(-1.0f, 1.0f) + grain_burst)) * envelope;
	}
}

// Snow: dry packed crunch, many sharp crisp cracks with no hiss or tail, over a quiet thump
void build_snow(std::vector<float> &samples, SeededRandom &random_source)
{
	samples.assign(seconds_to_samples(0.26f), 0.0f);
	int crack_count = 28 + static_cast<int>(random_source.next_unit_float() * 24.0f);
	for (int crack_index = 0; crack_index < crack_count; ++crack_index) {
		// Cracks bunch near start and thin out, like snow packing down
		float crack_time = 0.15f * std::pow(random_source.next_unit_float(), 1.5f);
		// Few loud cracks and many small ones, so crunch has grit
		float crack_amplitude = 0.12f + std::pow(random_source.next_unit_float(), 2.5f);
		float ring_hertz = random_source.next_range(2500.0f, 5500.0f);
		int crack_start = seconds_to_samples(crack_time);
		float ring_phase = 0.0f;
		for (int offset = 0; offset < seconds_to_samples(0.003f) && crack_start + offset < static_cast<int>(samples.size()); ++offset) {
			float time_seconds = static_cast<float>(offset) / footstep_sample_rate;
			ring_phase += two_pi * ring_hertz / footstep_sample_rate;
			float crack_body = 0.6f * random_source.next_range(-1.0f, 1.0f) + 0.6f * std::sin(ring_phase);
			samples[crack_start + offset] += crack_amplitude * crack_body * std::exp(-time_seconds / 0.0005f);
		}
	}
	// Low cut keeps crunch thin and dry, top is left open so cracks stay crisp
	OnePoleFilter low_cut_filter, top_filter;
	low_cut_filter.set_cutoff(1200.0f);
	top_filter.set_cutoff(9000.0f);
	for (float &sample_value : samples) sample_value = top_filter.low_pass(low_cut_filter.high_pass(sample_value));
	// Quiet dull thump added after filtering, so low cut does not remove it
	add_sine_blip(samples, 0.0f, 85.0f, 60.0f, 0.025f, 0.06f);
}

// Flowers and grass: airy rustle of stems brushing legs, with a soft footfall under it
void build_flowers(std::vector<float> &samples, SeededRandom &random_source)
{
	samples.assign(seconds_to_samples(0.4f), 0.0f);
	add_sine_blip(samples, 0.0f, 70.0f, 55.0f, 0.04f, 0.25f);
	OnePoleFilter hiss_filter, flutter_filter, soft_top_filter;
	hiss_filter.set_cutoff(1800.0f);
	soft_top_filter.set_cutoff(5000.0f);
	flutter_filter.set_cutoff(30.0f);
	for (int sample_index = 0; sample_index < static_cast<int>(samples.size()); ++sample_index) {
		float time_seconds = static_cast<float>(sample_index) / footstep_sample_rate;
		// Slowly wandering loudness, leaves touch at uneven moments
		float flutter = 0.5f + 4.0f * std::fabs(flutter_filter.low_pass(random_source.next_range(-1.0f, 1.0f)));
		float envelope = attack_decay_envelope(time_seconds, 0.04f, 0.09f);
		samples[sample_index] += soft_top_filter.low_pass(hiss_filter.high_pass(random_source.next_range(-1.0f, 1.0f))) * envelope * flutter * 0.5f;
	}
}

// Stone stairs: hard heel tap, then two fading echoes off stairwell walls
void build_stone(std::vector<float> &samples, SeededRandom &random_source)
{
	samples.assign(seconds_to_samples(0.6f), 0.0f);
	OnePoleFilter tap_filter;
	tap_filter.set_cutoff(random_source.next_range(2500.0f, 3500.0f));
	std::vector<float> dry_tap(seconds_to_samples(0.05f), 0.0f);
	for (int sample_index = 0; sample_index < static_cast<int>(dry_tap.size()); ++sample_index) {
		float time_seconds = static_cast<float>(sample_index) / footstep_sample_rate;
		dry_tap[sample_index] = tap_filter.low_pass(random_source.next_range(-1.0f, 1.0f)) * attack_decay_envelope(time_seconds, 0.001f, 0.008f);
	}
	add_sine_blip(samples, 0.0f, 180.0f, 140.0f, 0.012f, 0.3f);
	// Echo delays near 90 ms and 190 ms, like walls a few metres away
	float first_delay = random_source.next_range(0.08f, 0.1f);
	const float echo_delays[3] = { 0.0f, first_delay, first_delay * 2.1f };
	const float echo_gains[3] = { 1.0f, 0.32f, 0.12f };
	for (int echo_index = 0; echo_index < 3; ++echo_index) {
		int echo_start = seconds_to_samples(echo_delays[echo_index]);
		for (int sample_index = 0; sample_index < static_cast<int>(dry_tap.size()) && echo_start + sample_index < static_cast<int>(samples.size()); ++sample_index) {
			samples[echo_start + sample_index] += dry_tap[sample_index] * echo_gains[echo_index];
		}
	}
}

// Water: quick splash, then small droplets that chirp upward in pitch like bubbles popping
void build_water(std::vector<float> &samples, SeededRandom &random_source, bool shin_deep)
{
	float length_seconds = shin_deep ? 0.5f : 0.3f;
	samples.assign(seconds_to_samples(length_seconds), 0.0f);
	OnePoleFilter splash_filter, splash_filter_second, rumble_filter;
	rumble_filter.set_cutoff(250.0f);
	float splash_decay = shin_deep ? 0.08f : 0.04f;
	for (int sample_index = 0; sample_index < static_cast<int>(samples.size()); ++sample_index) {
		float time_seconds = static_cast<float>(sample_index) / footstep_sample_rate;
		// Splash is bright at impact and darkens as spray settles
		splash_filter.set_cutoff((shin_deep ? 500.0f : 900.0f) + 4000.0f * std::exp(-time_seconds / 0.05f));
		splash_filter_second.smoothing = splash_filter.smoothing;
		float noise = random_source.next_range(-1.0f, 1.0f);
		// Rough crackle of tiny drops gives splash its spatter
		float crackle = random_source.next_unit_float() < 0.03f ? 2.0f * noise : 0.0f;
		float splash = splash_filter_second.low_pass(splash_filter.low_pass(noise + crackle)) * attack_decay_envelope(time_seconds, 0.006f, splash_decay);
		float push = rumble_filter.low_pass(noise) * attack_decay_envelope(time_seconds, 0.015f, 0.05f);
		samples[sample_index] = splash + (shin_deep ? 1.5f : 0.6f) * push;
	}
	int droplet_count = shin_deep ? 5 + static_cast<int>(random_source.next_unit_float() * 4.0f) : 3 + static_cast<int>(random_source.next_unit_float() * 3.0f);
	for (int droplet_index = 0; droplet_index < droplet_count; ++droplet_index) {
		float droplet_hertz = shin_deep ? random_source.next_range(400.0f, 1200.0f) : random_source.next_range(900.0f, 2600.0f);
		float droplet_start = random_source.next_range(0.01f, length_seconds * 0.7f);
		add_sine_blip(samples, droplet_start, droplet_hertz, droplet_hertz * random_source.next_range(1.5f, 2.1f), random_source.next_range(0.006f, 0.014f), random_source.next_range(0.15f, 0.4f));
	}
}

}

std::vector<float> synthesise_footstep(FootstepSurface surface, uint32_t variation_seed)
{
	SeededRandom random_source(hash_unsigned_32(variation_seed * 2654435761U + static_cast<uint32_t>(surface) * 97U + 1U));
	std::vector<float> samples;
	float target_peak = 0.5f;
	switch (surface) {
	case FootstepSurface::wooden_floor: build_wooden_floor(samples, random_source); target_peak = 0.45f; break;
	case FootstepSurface::sand: build_sand(samples, random_source); target_peak = 0.4f; break;
	case FootstepSurface::snow: build_snow(samples, random_source); target_peak = 0.45f; break;
	case FootstepSurface::flowers: build_flowers(samples, random_source); target_peak = 0.3f; break;
	case FootstepSurface::shin_deep_water: build_water(samples, random_source, true); target_peak = 0.5f; break;
	case FootstepSurface::shallow_water: build_water(samples, random_source, false); target_peak = 0.35f; break;
	case FootstepSurface::stone: build_stone(samples, random_source); target_peak = 0.5f; break;
	}
	// Each sound scaled to its own peak so surfaces sit at sensible loudness next to each other
	float largest_magnitude = 0.0f;
	for (float sample_value : samples) largest_magnitude = std::max(largest_magnitude, std::fabs(sample_value));
	if (largest_magnitude > 0.0f) {
		for (float &sample_value : samples) sample_value *= target_peak / largest_magnitude;
	}
	// Short fade at end so a cut tail never clicks
	int fade_length = std::min(static_cast<int>(samples.size()), seconds_to_samples(0.01f));
	for (int offset = 0; offset < fade_length; ++offset) {
		samples[samples.size() - 1 - offset] *= static_cast<float>(offset) / fade_length;
	}
	return samples;
}
