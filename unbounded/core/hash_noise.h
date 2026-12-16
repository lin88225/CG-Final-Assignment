#ifndef HASH_NOISE_H
#define HASH_NOISE_H

#include <cstdint>
#include <cmath>

// Deterministic hashing so a world rebuilds identically from its seed and chunk coordinates

inline uint32_t hash_unsigned_32(uint32_t value)
{
	value ^= value >> 16;
	value *= 0x7feb352dU;
	value ^= value >> 15;
	value *= 0x846ca68bU;
	value ^= value >> 16;
	return value;
}

inline uint32_t hash_combine_coordinates(int64_t chunk_x, int64_t chunk_z, uint32_t world_seed, uint32_t salt)
{
	uint32_t hashed_value = hash_unsigned_32(world_seed ^ 0x9e3779b9U);
	hashed_value = hash_unsigned_32(hashed_value ^ static_cast<uint32_t>(chunk_x) ^ static_cast<uint32_t>(chunk_x >> 32) * 0x85ebca6bU);
	hashed_value = hash_unsigned_32(hashed_value ^ static_cast<uint32_t>(chunk_z) * 0xc2b2ae35U ^ static_cast<uint32_t>(chunk_z >> 32));
	return hash_unsigned_32(hashed_value ^ salt * 0x27d4eb2dU);
}

// Small stateful generator seeded from a hash, used inside one chunk
struct SeededRandom {
	uint32_t state;

	explicit SeededRandom(uint32_t seed_value) : state(seed_value ? seed_value : 0x1234567U) {}

	uint32_t next_unsigned()
	{
		state ^= state << 13;
		state ^= state >> 17;
		state ^= state << 5;
		return state;
	}

	// Uniform value in [0, 1)
	float next_unit_float()
	{
		return static_cast<float>(next_unsigned() >> 8) * (1.0f / 16777216.0f);
	}

	float next_range(float minimum_value, float maximum_value)
	{
		return minimum_value + (maximum_value - minimum_value) * next_unit_float();
	}
};

// Smooth value noise on a lattice, double input keeps far coordinates exact
inline double lattice_value(int64_t lattice_x, int64_t lattice_z, uint32_t world_seed)
{
	return static_cast<double>(hash_combine_coordinates(lattice_x, lattice_z, world_seed, 77U) & 0xffffffU) / 16777215.0;
}

inline double smooth_value_noise(double position_x, double position_z, uint32_t world_seed)
{
	double floor_x = std::floor(position_x);
	double floor_z = std::floor(position_z);
	int64_t lattice_x = static_cast<int64_t>(floor_x);
	int64_t lattice_z = static_cast<int64_t>(floor_z);
	double fraction_x = position_x - floor_x;
	double fraction_z = position_z - floor_z;
	// Quintic fade gives continuous slope across cells
	double fade_x = fraction_x * fraction_x * fraction_x * (fraction_x * (fraction_x * 6.0 - 15.0) + 10.0);
	double fade_z = fraction_z * fraction_z * fraction_z * (fraction_z * (fraction_z * 6.0 - 15.0) + 10.0);
	double corner_00 = lattice_value(lattice_x, lattice_z, world_seed);
	double corner_10 = lattice_value(lattice_x + 1, lattice_z, world_seed);
	double corner_01 = lattice_value(lattice_x, lattice_z + 1, world_seed);
	double corner_11 = lattice_value(lattice_x + 1, lattice_z + 1, world_seed);
	double lower_edge = corner_00 + (corner_10 - corner_00) * fade_x;
	double upper_edge = corner_01 + (corner_11 - corner_01) * fade_x;
	return lower_edge + (upper_edge - lower_edge) * fade_z;
}

// Sum of octaves, result roughly in [0, 1]
inline double layered_value_noise(double position_x, double position_z, uint32_t world_seed, int octave_count)
{
	double total_value = 0.0;
	double amplitude = 0.5;
	double frequency = 1.0;
	double amplitude_sum = 0.0;
	for (int octave_index = 0; octave_index < octave_count; ++octave_index) {
		total_value += amplitude * smooth_value_noise(position_x * frequency, position_z * frequency, world_seed + static_cast<uint32_t>(octave_index) * 101U);
		amplitude_sum += amplitude;
		amplitude *= 0.5;
		frequency *= 2.0;
	}
	return total_value / amplitude_sum;
}

#endif
