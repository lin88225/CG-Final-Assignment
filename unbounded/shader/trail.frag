#version 330 core

// Marks multiply what is already on screen, so they darken sand or brighten water
in vec2 mark_uv;
in vec3 mark_colour;
in float mark_age;
out vec4 multiplier_output;

uniform int trail_style;

void main()
{
	float radial_distance = length(mark_uv);
	float strength = 0.0;
	if (trail_style == 0 || trail_style == 1) {
		// Footprint: oval sole toward walking direction, round heel behind
		// Sampled on a 5 by 8 grid with hard edges, so print reads as pixel art
		vec2 block_uv = (floor((mark_uv * 0.5 + 0.5) * vec2(5.0, 8.0)) + 0.5) / vec2(5.0, 8.0) * 2.0 - 1.0;
		vec2 sole_uv = vec2(block_uv.x * 1.1, block_uv.y * 0.9 + 0.12);
		vec2 heel_uv = vec2(block_uv.x * 1.3, (block_uv.y - 0.55) * 1.6);
		float footprint_shape = max(step(length(sole_uv), 0.62), step(length(heel_uv), 0.52));
		strength = footprint_shape * (1.0 - smoothstep(90.0, 140.0, mark_age));
	} else if (trail_style == 2) {
		// Crushed patch with ragged edge
		float ragged_edge = 0.75 + 0.15 * sin(mark_uv.x * 9.0) * sin(mark_uv.y * 7.0);
		strength = 1.0 - smoothstep(ragged_edge - 0.15, ragged_edge, radial_distance);
	} else {
		// Packet of three rings, same speed and spacing as wake slope in sky_common.glsl
		// Mark quad spans 1.6 m each side of step, so uv distance times 1.6 is metres
		float distance_in_metres = radial_distance * 1.6;
		float front_radius = 0.15 + mark_age * 1.1;
		float ring_sum = 0.0;
		for (int ring_index = 0; ring_index < 3; ++ring_index) {
			float ring_radius = front_radius - float(ring_index) * 0.42;
			if (ring_radius <= 0.0) continue;
			float ring_weight = 1.0 / (1.0 + float(ring_index) * 1.2);
			ring_sum += ring_weight * (1.0 - smoothstep(0.0, 0.045, abs(distance_in_metres - ring_radius)));
		}
		float edge_fade = 1.0 - smoothstep(0.75, 1.0, radial_distance);
		strength = ring_sum * edge_fade * exp(-mark_age * 0.7) * (1.0 - smoothstep(1.5, 3.2, mark_age));
	}
	if (strength <= 0.003) {
		discard;
	}
	multiplier_output = vec4(mix(vec3(1.0), mark_colour, strength), 1.0);
}
