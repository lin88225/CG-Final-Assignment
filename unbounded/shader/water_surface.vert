#version 330 core

// Flat water sheet over flooded floors, one big quad that follows camera
layout(location = 0) in vec2 sheet_corner;

uniform mat4 view_projection;
uniform vec3 sheet_centre;
uniform float sheet_half_size;
uniform float water_height;

out vec3 world_position;

void main()
{
	world_position = vec3(sheet_centre.x + sheet_corner.x * sheet_half_size, water_height, sheet_centre.z + sheet_corner.y * sheet_half_size);
	gl_Position = view_projection * vec4(world_position, 1.0);
}
