// Shared sky, cloud and water formulas, pasted into shaders by include line in frame_pipeline.cpp
// cpu_ray_tracer.cpp holds same maths in C++ so a traced ray that escapes sees identical sky

uniform vec3 sky_zenith_colour;
uniform vec3 sky_horizon_colour;
uniform vec3 celestial_direction;
uniform vec3 celestial_colour;
uniform float celestial_angular_radius;
uniform float cloud_coverage;
uniform vec3 cloud_lit_colour;
uniform vec3 cloud_shadow_colour;
uniform float cloud_time;
uniform float water_horizon_enabled;
uniform vec3 water_albedo;
uniform float water_reflectivity;
uniform vec3 water_ambient_colour;

float sky_hash_unit(ivec2 lattice_point)
{
	uint hashed_value = uint(lattice_point.x) * 0x8da6b343u ^ uint(lattice_point.y) * 0xd8163841u;
	hashed_value ^= hashed_value >> 16;
	hashed_value *= 0x7feb352du;
	hashed_value ^= hashed_value >> 15;
	hashed_value *= 0x846ca68bu;
	hashed_value ^= hashed_value >> 16;
	return float(hashed_value & 0xffffffu) / 16777215.0;
}

float sky_value_noise(vec2 position)
{
	vec2 cell = floor(position);
	vec2 fraction = position - cell;
	vec2 fade = fraction * fraction * (3.0 - 2.0 * fraction);
	ivec2 cell_index = ivec2(cell);
	float corner_00 = sky_hash_unit(cell_index);
	float corner_10 = sky_hash_unit(cell_index + ivec2(1, 0));
	float corner_01 = sky_hash_unit(cell_index + ivec2(0, 1));
	float corner_11 = sky_hash_unit(cell_index + ivec2(1, 1));
	return mix(mix(corner_00, corner_10, fade.x), mix(corner_01, corner_11, fade.x), fade.y);
}

float cloud_density(vec2 position)
{
	float density_sum = 0.0;
	float amplitude = 0.5;
	for (int octave_index = 0; octave_index < 4; ++octave_index) {
		density_sum += amplitude * sky_value_noise(position);
		position = position * 2.03 + vec2(17.1, 9.3);
		amplitude *= 0.5;
	}
	return density_sum / 0.9375;
}

// Cumulus banks round horizon: azimuth maps onto a circle in noise space, height moves outward from it
// Density drops with height so masses narrow into towers, top edge lit, rest in soft shadow
float cloud_bank_density(vec3 view_direction)
{
	float height = max(view_direction.y, 0.0);
	// Height pushes outward from circle centre, so towers stand upright instead of leaning
	vec2 noise_position = normalize(view_direction.xz + vec2(1e-5)) * (2.6 + height * 2.6) + vec2(cloud_time * 0.004, 0.0);
	return cloud_density(noise_position) - height * 0.7;
}

vec3 add_clouds(vec3 base_colour, vec3 view_direction)
{
	if (cloud_coverage <= 0.0 || view_direction.y <= 0.0) {
		return base_colour;
	}
	float threshold = 1.0 - cloud_coverage;
	float density = cloud_bank_density(view_direction);
	float cloud_mask = smoothstep(threshold, threshold + 0.02, density);
	// Less cloud just above this point means this is an upper edge facing sun
	float density_above = cloud_bank_density(normalize(view_direction + vec3(0.0, 0.025, 0.0)));
	vec3 cloud_colour = density_above < density - 0.012 ? cloud_lit_colour : cloud_shadow_colour;
	float base_fade = smoothstep(0.0, 0.03, view_direction.y);
	return mix(base_colour, cloud_colour, cloud_mask * base_fade);
}

vec3 sky_above_horizon(vec3 view_direction)
{
	float elevation = clamp(view_direction.y, -0.2, 1.0);
	vec3 gradient_colour = mix(sky_horizon_colour, sky_zenith_colour, pow(max(elevation, 0.0), 0.55));
	float angle_to_disc = acos(clamp(dot(view_direction, celestial_direction), -1.0, 1.0));
	float disc_mask = 1.0 - smoothstep(celestial_angular_radius * 0.85, celestial_angular_radius, angle_to_disc);
	// Tight halo only, a wide one lifts whole sky toward white under a bright sun
	float halo = exp(-angle_to_disc * 14.0) * 0.05 + exp(-angle_to_disc * 4.0) * 0.008;
	vec3 sky_colour = gradient_colour + celestial_colour * (disc_mask + halo);
	return add_clouds(sky_colour, view_direction);
}

// Water texture: slow swell, wind chop on a coarse texel grid and rings spreading from each step
// cpu_ray_tracer.cpp repeats these sums line for line so traced and raster water match
// Every term repeats exactly every 256 m, so offset can wrap at 256 m with no visible jump however far player walks
const int water_wake_limit = 24;
uniform vec4 water_wake_sources[water_wake_limit];
uniform int water_wake_count;
// Absolute position of local origin, wrapped into [0, 256) m
uniform vec2 water_world_offset;

const float water_pattern_period = 256.0;
// Wave numbers are whole cycles per 256 m
const float water_wave_unit = 6.2831853 / water_pattern_period;

int positive_modulo(int value, int period)
{
	return ((value % period) + period) % period;
}

// Value noise whose lattice wraps after given cell counts, so pattern tiles seamlessly
float water_periodic_noise(vec2 position, ivec2 period_cells)
{
	vec2 cell = floor(position);
	vec2 fraction = position - cell;
	vec2 fade = fraction * fraction * (3.0 - 2.0 * fraction);
	ivec2 cell_index = ivec2(cell);
	ivec2 cell_low = ivec2(positive_modulo(cell_index.x, period_cells.x), positive_modulo(cell_index.y, period_cells.y));
	ivec2 cell_high = ivec2(positive_modulo(cell_index.x + 1, period_cells.x), positive_modulo(cell_index.y + 1, period_cells.y));
	float corner_00 = sky_hash_unit(cell_low);
	float corner_10 = sky_hash_unit(ivec2(cell_high.x, cell_low.y));
	float corner_01 = sky_hash_unit(ivec2(cell_low.x, cell_high.y));
	float corner_11 = sky_hash_unit(cell_high);
	return mix(mix(corner_00, corner_10, fade.x), mix(corner_01, corner_11, fade.x), fade.y);
}

// Slope of periodic noise by finite difference, half a cell apart
vec2 water_noise_slope(vec2 noise_position, ivec2 period_cells)
{
	float centre_value = water_periodic_noise(noise_position, period_cells);
	return vec2(water_periodic_noise(noise_position + vec2(0.5, 0.0), period_cells) - centre_value,
		water_periodic_noise(noise_position + vec2(0.0, 0.5), period_cells) - centre_value);
}

// Each wake is a short packet of rings behind a front that moves out at walking pace
vec2 water_wake_slope(vec2 local_xz)
{
	vec2 slope_sum = vec2(0.0);
	for (int wake_index = 0; wake_index < water_wake_count; ++wake_index) {
		vec4 wake_source = water_wake_sources[wake_index];
		vec2 offset_from_step = local_xz - wake_source.xy;
		float distance_from_step = length(offset_from_step);
		float front_radius = 0.15 + wake_source.z * 1.1;
		float distance_behind_front = front_radius - distance_from_step;
		if (distance_behind_front < 0.0 || distance_behind_front > 1.3) continue;
		// Rings 0.42 m apart, sharp leading edge, weaker inside and as packet spreads and ages
		float envelope = smoothstep(0.0, 0.06, distance_behind_front) * exp(-distance_behind_front * 2.4) * exp(-wake_source.z * 0.8) / (1.0 + front_radius * 0.9);
		slope_sum += offset_from_step / max(distance_from_step, 1e-3) * cos(distance_behind_front * 15.0) * envelope * wake_source.w;
	}
	return slope_sum;
}

const float water_facet_size = 0.5;

vec3 water_ripple_normal(vec2 local_xz, float time_seconds, float view_distance)
{
	// Low poly water: surface is cut into flat triangles half a metre across, each one takes the slope at its own centre
	// Far away, where facets shrink below a screen pixel, they blend back to smooth so nothing shimmers
	vec2 true_xz = local_xz + water_world_offset;
	vec2 facet_position = true_xz / water_facet_size;
	vec2 facet_cell = floor(facet_position);
	vec2 inside_cell = facet_position - facet_cell;
	vec2 triangle_centre = inside_cell.x + inside_cell.y > 1.0 ? vec2(2.0 / 3.0) : vec2(1.0 / 3.0);
	vec2 faceted_xz = (facet_cell + triangle_centre) * water_facet_size;
	vec2 world_xz = mix(faceted_xz, true_xz, smoothstep(16.0, 40.0, view_distance));
	vec2 slope = vec2(
		0.018 * cos(world_xz.x * 69.0 * water_wave_unit + time_seconds * 1.1) + 0.01 * cos(world_xz.x * 126.0 * water_wave_unit + world_xz.y * 53.0 * water_wave_unit + time_seconds * 1.7),
		0.018 * cos(world_xz.y * 77.0 * water_wave_unit + time_seconds * 0.9) + 0.01 * cos(world_xz.y * 110.0 * water_wave_unit - world_xz.x * 45.0 * water_wave_unit + time_seconds * 1.5));
	// Chop adds streaks and cross ripples, fades out by 30 m
	float chop_strength = 1.0 - smoothstep(8.0, 30.0, view_distance);
	if (chop_strength > 0.0) {
		vec2 texel_xz = world_xz;
		// Long streaks across wind, then short cross ripples, both drift with time. Scales give whole cells per 256 m
		vec2 streak_slope = water_noise_slope(texel_xz * vec2(0.75, 2.5) + vec2(time_seconds * 0.3, time_seconds * 0.08), ivec2(192, 640));
		vec2 cross_slope = water_noise_slope(texel_xz * vec2(3.0, 2.25) - vec2(time_seconds * 0.5, time_seconds * 0.6), ivec2(768, 576));
		slope += (streak_slope * vec2(0.75, 2.5) * 0.07 + cross_slope * vec2(3.0, 2.25) * 0.018) * chop_strength;
	}
	slope += water_wake_slope(world_xz - water_world_offset);
	return normalize(vec3(-slope.x, 1.0, -slope.y));
}

// Single texel glints near camera, a new random set lights up three times a second
float water_glint(vec2 local_xz, float time_seconds, float view_distance)
{
	ivec2 texel_cell = ivec2(floor((local_xz + water_world_offset) * 6.0));
	// 1536 texels make 256 m, so glints repeat with rest of pattern
	texel_cell = ivec2(positive_modulo(texel_cell.x, 1536), positive_modulo(texel_cell.y, 1536));
	int twinkle_step = int(floor(time_seconds * 3.0));
	float texel_random = sky_hash_unit(texel_cell + ivec2(twinkle_step * 7919, twinkle_step * 104729));
	return step(0.992, texel_random) * (1.0 - smoothstep(3.0, 16.0, view_distance));
}

// Colour of water seen along a ray that hits it, lit colour is what a matt surface would show there
vec3 water_surface_colour(vec3 view_direction, vec3 water_normal, vec3 lit_colour)
{
	vec3 reflected_direction = reflect(view_direction, water_normal);
	reflected_direction.y = abs(reflected_direction.y);
	return mix(lit_colour, sky_above_horizon(reflected_direction), water_reflectivity);
}

// Shared with ray tracer so a miss there looks identical
vec3 sky_radiance(vec3 view_direction)
{
	if (water_horizon_enabled > 0.5 && view_direction.y < 0.0) {
		// Water past streamed ground, so mirror floor runs on to horizon
		return water_surface_colour(view_direction, vec3(0.0, 1.0, 0.0), water_albedo * water_ambient_colour);
	}
	return sky_above_horizon(view_direction);
}
