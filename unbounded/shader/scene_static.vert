#version 330 core

// Static props and ground, drawn instanced
layout(location = 0) in vec3 vertex_position;
layout(location = 1) in vec3 vertex_normal;
layout(location = 2) in vec3 vertex_colour;
layout(location = 3) in vec2 vertex_texture_coordinate;
layout(location = 4) in vec4 instance_matrix_column_0;
layout(location = 5) in vec4 instance_matrix_column_1;
layout(location = 6) in vec4 instance_matrix_column_2;
layout(location = 7) in vec4 instance_matrix_column_3;
layout(location = 8) in vec4 instance_tint_and_sway;

uniform mat4 view_projection;
uniform float time_seconds;
uniform vec3 wind_direction;
uniform vec2 snap_resolution;
uniform float vertex_snap_enabled;
// Footsteps through flowers as local x and z
uniform vec3 bend_marks[128];
uniform int bend_mark_count;
// Set for door leaf only, plane of its doorway
uniform float portal_enabled;
uniform vec4 portal_plane;
uniform vec3 eye_position;

out vec3 world_position;
out vec3 world_normal;
out vec3 surface_colour;
out vec2 texture_coordinate;

void main()
{
	mat4 instance_matrix = mat4(instance_matrix_column_0, instance_matrix_column_1, instance_matrix_column_2, instance_matrix_column_3);
	vec4 placed_position = instance_matrix * vec4(vertex_position, 1.0);

	// Wind bends tall parts more than base, phase varies across field
	float sway_amount = instance_tint_and_sway.w * max(vertex_position.y, 0.0);
	float sway_wave = sin(time_seconds * 1.6 + placed_position.x * 0.35 + placed_position.z * 0.22) + 0.4 * sin(time_seconds * 3.1 + placed_position.z);
	placed_position.xz += wind_direction.xz * sway_amount * sway_wave * 0.3;

	// Plants with strong sway fold over where she has walked, ground and doors have no sway
	// Each mark is x, z and how far pressed, a vertex hinges about its own ground point so stems lean in steps
	if (instance_tint_and_sway.w > 0.1) {
		float flatten_amount = 0.0;
		vec2 push_direction = vec2(0.0);
		for (int mark_index = 0; mark_index < bend_mark_count; ++mark_index) {
			vec2 offset = placed_position.xz - bend_marks[mark_index].xy;
			float distance_to_mark = length(offset);
			float amount = (1.0 - smoothstep(0.3, 0.75, distance_to_mark)) * bend_marks[mark_index].z;
			if (amount > flatten_amount) {
				flatten_amount = amount;
				push_direction = offset / max(distance_to_mark, 0.001);
			}
		}
		float plant_height = max(placed_position.y - instance_matrix_column_3.y, 0.0);
		// Tips fold further than stem bases, so a stem curves as it goes down
		float fold_angle = flatten_amount * 1.45 * mix(0.6, 1.0, clamp(plant_height / 0.5, 0.0, 1.0));
		placed_position.y = instance_matrix_column_3.y + plant_height * cos(fold_angle) + 0.02 * flatten_amount * clamp(plant_height / 0.1, 0.0, 1.0);
		placed_position.xz += push_direction * plant_height * sin(fold_angle);
	}

	// Slide points behind doorway along view ray to just in front of black panel, screen position is unchanged
	if (portal_enabled > 0.5) {
		float point_side = dot(portal_plane.xyz, placed_position.xyz) + portal_plane.w;
		float eye_side = dot(portal_plane.xyz, eye_position) + portal_plane.w;
		if (point_side < 0.0 && eye_side > 0.0) {
			float target_side = max(point_side * 0.012, -0.015);
			placed_position.xyz = eye_position + (placed_position.xyz - eye_position) * ((target_side - eye_side) / (point_side - eye_side));
		}
	}

	world_position = placed_position.xyz;
	world_normal = normalize(mat3(instance_matrix) * vertex_normal);
	surface_colour = vertex_colour * instance_tint_and_sway.rgb;
	texture_coordinate = vertex_texture_coordinate;

	vec4 clip_position = view_projection * placed_position;
	// PS1 style vertex snap to low resolution pixel grid
	if (vertex_snap_enabled > 0.5 && clip_position.w > 0.0) {
		vec2 half_grid = snap_resolution * 0.5;
		clip_position.xy = floor(clip_position.xy / clip_position.w * half_grid + 0.5) / half_grid * clip_position.w;
	}
	gl_Position = clip_position;
}
