// Unit tests for parts that run without a window: noise, BVH, tracer, doors, trail, dialogue and world data
// Run with "ctest" in build folder, or "./unbounded_tests" directly. Exit code is number of failed checks

#include <core/hash_noise.h>
#include <world/world_definitions.h>
#include <core/resource_paths.h>

#include <chrono>
#include <cmath>
#include <functional>
#include <iostream>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {
int failed_check_count = 0;
int passed_check_count = 0;
std::string current_test_name;

// Records one check, prints only failures so output stays short
void check(bool condition, const std::string &description)
{
	if (condition) {
		passed_check_count++;
	} else {
		failed_check_count++;
		std::cout << "  FAIL in " << current_test_name << ": " << description << std::endl;
	}
}

void run_test(const std::string &test_name, const std::function<void()> &test_body)
{
	current_test_name = test_name;
	int failures_before = failed_check_count;
	test_body();
	std::cout << (failed_check_count == failures_before ? "[pass] " : "[FAIL] ") << test_name << std::endl;
}

void test_hash_noise()
{
	check(hash_combine_coordinates(12, -40, 99U, 3U) == hash_combine_coordinates(12, -40, 99U, 3U), "same chunk and seed give same hash");
	check(hash_combine_coordinates(12, -40, 99U, 3U) != hash_combine_coordinates(13, -40, 99U, 3U), "neighbour chunk gives different hash");
	check(hash_combine_coordinates(12, -40, 99U, 3U) != hash_combine_coordinates(12, -40, 100U, 3U), "new seed gives different hash");
	// Chunks far past 32 bit range must still differ, world is unbounded
	check(hash_combine_coordinates(int64_t(1) << 33, 0, 7U, 0U) != hash_combine_coordinates(0, 0, 7U, 0U), "far chunk does not alias origin chunk");

	SeededRandom first_generator(1234U), second_generator(1234U);
	bool sequences_match = true;
	bool values_in_range = true;
	for (int draw_index = 0; draw_index < 1000; ++draw_index) {
		float first_value = first_generator.next_unit_float();
		sequences_match = sequences_match && first_value == second_generator.next_unit_float();
		values_in_range = values_in_range && first_value >= 0.0f && first_value < 1.0f;
	}
	check(sequences_match, "seeded generator repeats exactly");
	check(values_in_range, "unit floats stay in [0, 1)");

	// Noise must stay in range and change smoothly, far from origin too
	bool noise_in_range = true;
	double largest_step = 0.0;
	for (int sample_index = 0; sample_index < 2000; ++sample_index) {
		double sample_x = 1.0e6 + sample_index * 0.01;
		double noise_value = smooth_value_noise(sample_x, -3.0e5, 42U);
		double next_value = smooth_value_noise(sample_x + 0.01, -3.0e5, 42U);
		noise_in_range = noise_in_range && noise_value >= 0.0 && noise_value <= 1.0;
		largest_step = std::max(largest_step, std::fabs(next_value - noise_value));
	}
	check(noise_in_range, "value noise stays in [0, 1] a million metres out");
	check(largest_step < 0.05, "value noise has no jumps between 1 cm samples");
}
}

int main()
{
	run_test("hash and noise are deterministic and smooth", test_hash_noise);
	std::cout << passed_check_count << " checks passed, " << failed_check_count << " failed" << std::endl;
	return failed_check_count;
}
