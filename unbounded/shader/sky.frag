#version 330 core

in vec2 screen_uv;

layout(location = 0) out vec3 direct_light_output;
layout(location = 1) out vec3 ambient_light_output;
layout(location = 2) out vec4 view_normal_output;

uniform mat4 inverse_view_projection;
uniform vec3 camera_position;

uniform vec3 sky_zenith_colour;
uniform vec3 sky_horizon_colour;
uniform vec3 celestial_direction;
uniform vec3 celestial_colour;
uniform float celestial_angular_radius;

// Gradient with sun or moon disc and a tight halo
vec3 sky_radiance(vec3 view_direction)
{
	float elevation = clamp(view_direction.y, -0.2, 1.0);
	vec3 gradient_colour = mix(sky_horizon_colour, sky_zenith_colour, pow(max(elevation, 0.0), 0.55));
	float angle_to_disc = acos(clamp(dot(view_direction, celestial_direction), -1.0, 1.0));
	float disc_mask = 1.0 - smoothstep(celestial_angular_radius * 0.85, celestial_angular_radius, angle_to_disc);
	float halo = exp(-angle_to_disc * 14.0) * 0.05 + exp(-angle_to_disc * 4.0) * 0.008;
	return gradient_colour + celestial_colour * (disc_mask + halo);
}

void main()
{
	vec4 far_point = inverse_view_projection * vec4(screen_uv * 2.0 - 1.0, 1.0, 1.0);
	vec3 view_direction = normalize(far_point.xyz / far_point.w - camera_position);
	direct_light_output = sky_radiance(view_direction);
	ambient_light_output = vec3(0.0);
	view_normal_output = vec4(0.0);
}
