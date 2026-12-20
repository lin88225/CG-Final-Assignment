#ifndef FOOTSTEP_SOUNDS_H
#define FOOTSTEP_SOUNDS_H

#include <cstdint>
#include <vector>

// Ground types that sound different underfoot, set per world in WorldDefinition
enum class FootstepSurface { wooden_floor, sand, snow, flowers, shin_deep_water, shallow_water, stone };

const int footstep_sample_rate = 48000;

// Builds one footstep as mono samples in [-1, 1], seed picks a variation so steps never repeat exactly
// All sounds are made here from noise and sine waves, so project ships no audio files
std::vector<float> synthesise_footstep(FootstepSurface surface, uint32_t variation_seed);

#endif
