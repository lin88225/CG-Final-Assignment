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

// Flat water for now, swell, chop and wakes come later
vec3 water_ripple_normal(vec2 local_xz, float time_seconds, float view_distance)
{
	return vec3(0.0, 1.0, 0.0);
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
