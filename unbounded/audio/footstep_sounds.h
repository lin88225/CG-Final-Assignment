#ifndef FOOTSTEP_SOUNDS_H
#define FOOTSTEP_SOUNDS_H

#include <cstdint>
#include <vector>

// Ground types that sound different underfoot, set per world in WorldDefinition
enum class FootstepSurface { wooden_floor, sand, snow, flowers, shin_deep_water, silent, stone };

const int footstep_sample_rate = 48000;

// Word used in sound file names, such as wood for sounds/wood_1.wav, empty for silent
const char *footstep_surface_name(FootstepSurface surface);

// Loads sounds/<name>_1.wav, sounds/<name>_2.wav and so on until a number is missing
// Each comes back as mono samples in [-1, 1] at footstep_sample_rate, scaled to a set loudness with a short fade at the end
// A surface with no files gives an empty list and stays silent
std::vector<std::vector<float>> load_footstep_sounds(FootstepSurface surface);

#endif
