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

// Old floorboard: low knock, heel click, and now and then a creak to suit dusk bedroom
void build_wooden_floor(std::vector<float> &samples, SeededRandom &random_source)
{
	samples.assign(seconds_to_samples(0.35f), 0.0f);
	float knock_hertz = random_source.next_range(95.0f, 130.0f);
	add_sine_blip(samples, 0.0f, knock_hertz * 1.3f, knock_hertz, 0.035f, 0.7f);
	add_sine_blip(samples, 0.0f, knock_hertz * 2.7f, knock_hertz * 2.5f, 0.015f, 0.25f);
	OnePoleFilter click_filter;
	click_filter.set_cutoff(3000.0f);
	for (int sample_index = 0; sample_index < seconds_to_samples(0.006f); ++sample_index) {
		float time_seconds = static_cast<float>(sample_index) / footstep_sample_rate;
		samples[sample_index] += 0.5f * click_filter.high_pass(random_source.next_range(-1.0f, 1.0f)) * attack_decay_envelope(time_seconds, 0.0005f, 0.002f);
	}
	if (random_source.next_unit_float() < 0.3f) {
		float creak_hertz = random_source.next_range(380.0f, 620.0f);
		float phase = 0.0f;
		int creak_start = seconds_to_samples(0.03f);
		OnePoleFilter creak_filter;
		creak_filter.set_cutoff(1800.0f);
		for (int sample_index = creak_start; sample_index < static_cast<int>(samples.size()); ++sample_index) {
			float time_seconds = static_cast<float>(sample_index - creak_start) / footstep_sample_rate;
			// Pitch sags and wobbles like wood fibres rubbing
			float frequency = creak_hertz * (1.0f - 0.25f * time_seconds) * (1.0f + 0.04f * std::sin(two_pi * 31.0f * time_seconds));
			phase += two_pi * frequency / footstep_sample_rate;
			float rasp = std::sin(phase) > 0.6f ? 1.0f : -0.3f;
			samples[sample_index] += 0.09f * creak_filter.low_pass(rasp) * std::sin(3.14159f * std::min(1.0f, time_seconds / 0.3f));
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

// Snow: many tiny cracks packed into a short crunch over a dull thump
void build_snow(std::vector<float> &samples, SeededRandom &random_source)
{
	samples.assign(seconds_to_samples(0.32f), 0.0f);
	int crack_count = 40 + static_cast<int>(random_source.next_unit_float() * 40.0f);
	OnePoleFilter bright_filter, top_filter;
	bright_filter.set_cutoff(1500.0f);
	top_filter.set_cutoff(6500.0f);
	for (int crack_index = 0; crack_index < crack_count; ++crack_index) {
		// Cracks bunch near start and thin out, like snow packing down
		float crack_time = 0.2f * std::pow(random_source.next_unit_float(), 1.6f);
		float crack_amplitude = random_source.next_range(0.2f, 1.0f) * (1.0f - crack_time * 3.5f);
		int crack_start = seconds_to_samples(crack_time);
		for (int offset = 0; offset < seconds_to_samples(0.004f) && crack_start + offset < static_cast<int>(samples.size()); ++offset) {
			float time_seconds = static_cast<float>(offset) / footstep_sample_rate;
			samples[crack_start + offset] += crack_amplitude * random_source.next_range(-1.0f, 1.0f) * std::exp(-time_seconds / 0.0008f);
		}
	}
	// Band between 1.5 and 6.5 kHz is where packed snow squeaks, rest is cut so it never hisses
	for (float &sample_value : samples) sample_value = top_filter.low_pass(bright_filter.high_pass(sample_value) + 0.25f * sample_value);
	OnePoleFilter second_top_filter;
	second_top_filter.set_cutoff(4500.0f);
	for (float &sample_value : samples) sample_value = second_top_filter.low_pass(sample_value);
	// Dull thump added after filtering, so band filter does not thin it out
	add_sine_blip(samples, 0.0f, 85.0f, 60.0f, 0.03f, 0.12f);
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

// Water: splash whose brightness falls as spray settles, then bubbles rising in pitch
void build_water(std::vector<float> &samples, SeededRandom &random_source, bool shin_deep)
{
	float length_seconds = shin_deep ? 0.5f : 0.3f;
	samples.assign(seconds_to_samples(length_seconds), 0.0f);
	OnePoleFilter splash_filter;
	float splash_decay = shin_deep ? 0.07f : 0.035f;
	for (int sample_index = 0; sample_index < static_cast<int>(samples.size()); ++sample_index) {
		float time_seconds = static_cast<float>(sample_index) / footstep_sample_rate;
		splash_filter.set_cutoff(600.0f + 3800.0f * std::exp(-time_seconds / 0.08f));
		samples[sample_index] = splash_filter.low_pass(random_source.next_range(-1.0f, 1.0f)) * attack_decay_envelope(time_seconds, shin_deep ? 0.02f : 0.008f, splash_decay);
	}
	int bubble_count = shin_deep ? 4 + static_cast<int>(random_source.next_unit_float() * 4.0f) : 1 + static_cast<int>(random_source.next_unit_float() * 2.0f);
	for (int bubble_index = 0; bubble_index < bubble_count; ++bubble_index) {
		float bubble_hertz = random_source.next_range(350.0f, 1100.0f);
		add_sine_blip(samples, random_source.next_range(0.02f, length_seconds * 0.55f), bubble_hertz, bubble_hertz * 1.8f, random_source.next_range(0.012f, 0.03f), random_source.next_range(0.15f, 0.35f));
	}
}

}

std::vector<float> synthesise_footstep(FootstepSurface surface, uint32_t variation_seed)
{
	SeededRandom random_source(hash_unsigned_32(variation_seed * 2654435761U + static_cast<uint32_t>(surface) * 97U + 1U));
	std::vector<float> samples;
	float target_peak = 0.5f;
	switch (surface) {
	case FootstepSurface::wooden_floor: build_wooden_floor(samples, random_source); target_peak = 0.55f; break;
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
