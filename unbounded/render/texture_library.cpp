#include "texture_library.h"

#include <core/hash_noise.h>
#include <core/resource_paths.h>

#include <GLFW/glfw3.h>
#include <stb_image.h>
#include <stb_image_write.h>

#include <cmath>
#include <functional>
#include <iostream>
#include <algorithm>

namespace {

float srgb_byte_to_linear(uint8_t srgb_value)
{
	float normalised_value = srgb_value / 255.0f;
	return normalised_value <= 0.04045f ? normalised_value / 12.92f : std::pow((normalised_value + 0.055f) / 1.055f, 2.4f);
}

// Tiling value noise, period keeps texture seamless when repeated
float tiling_noise(float position_x, float position_y, int period, uint32_t seed)
{
	int cell_x = static_cast<int>(std::floor(position_x));
	int cell_y = static_cast<int>(std::floor(position_y));
	float fraction_x = position_x - cell_x;
	float fraction_y = position_y - cell_y;
	auto corner_value = [&](int corner_x, int corner_y) {
		int wrapped_x = ((corner_x % period) + period) % period;
		int wrapped_y = ((corner_y % period) + period) % period;
		return (hash_combine_coordinates(wrapped_x, wrapped_y, seed, 3U) & 0xffff) / 65535.0f;
	};
	float fade_x = fraction_x * fraction_x * (3.0f - 2.0f * fraction_x);
	float fade_y = fraction_y * fraction_y * (3.0f - 2.0f * fraction_y);
	float lower_edge = corner_value(cell_x, cell_y) + (corner_value(cell_x + 1, cell_y) - corner_value(cell_x, cell_y)) * fade_x;
	float upper_edge = corner_value(cell_x, cell_y + 1) + (corner_value(cell_x + 1, cell_y + 1) - corner_value(cell_x, cell_y + 1)) * fade_x;
	return lower_edge + (upper_edge - lower_edge) * fade_y;
}

using PixelPainter = std::function<glm::vec3(int pixel_x, int pixel_y, float coordinate_u, float coordinate_v)>;

// Painting waits until register_image asks for it, a PNG in textures folder means it never runs
std::function<std::shared_ptr<CpuImage>()> paint_image(int image_size, PixelPainter painter)
{
	return [image_size, painter]() {
		auto image_data = std::make_shared<CpuImage>();
		image_data->width = image_size;
		image_data->height = image_size;
		image_data->rgba_pixels.resize(static_cast<size_t>(image_size) * image_size * 4);
		for (int pixel_y = 0; pixel_y < image_size; ++pixel_y) {
			for (int pixel_x = 0; pixel_x < image_size; ++pixel_x) {
				glm::vec3 painted_colour = glm::clamp(painter(pixel_x, pixel_y, (pixel_x + 0.5f) / image_size, (pixel_y + 0.5f) / image_size), 0.0f, 1.0f);
				size_t byte_offset = (static_cast<size_t>(pixel_y) * image_size + pixel_x) * 4;
				image_data->rgba_pixels[byte_offset + 0] = static_cast<uint8_t>(painted_colour.r * 255.0f + 0.5f);
				image_data->rgba_pixels[byte_offset + 1] = static_cast<uint8_t>(painted_colour.g * 255.0f + 0.5f);
				image_data->rgba_pixels[byte_offset + 2] = static_cast<uint8_t>(painted_colour.b * 255.0f + 0.5f);
				image_data->rgba_pixels[byte_offset + 3] = 255;
			}
		}
		return image_data;
	};
}

std::shared_ptr<CpuImage> load_png_override(const std::string &texture_name)
{
	std::string relative_path = "textures/" + texture_name + ".png";
	if (!resource_exists(relative_path)) {
		return nullptr;
	}
	int image_width = 0, image_height = 0, channel_count = 0;
	uint8_t *loaded_pixels = stbi_load(resolve_resource_path(relative_path).c_str(), &image_width, &image_height, &channel_count, 4);
	if (!loaded_pixels) {
		return nullptr;
	}
	auto image_data = std::make_shared<CpuImage>();
	image_data->width = image_width;
	image_data->height = image_height;
	image_data->rgba_pixels.assign(loaded_pixels, loaded_pixels + static_cast<size_t>(image_width) * image_height * 4);
	stbi_image_free(loaded_pixels);
	std::cout << "Loaded texture override " << relative_path << std::endl;
	return image_data;
}

}

void CpuImage::build_linear_table()
{
	linear_pixels.resize(static_cast<size_t>(width) * height);
	for (size_t pixel_index = 0; pixel_index < linear_pixels.size(); ++pixel_index) {
		linear_pixels[pixel_index] = glm::vec3(
			srgb_byte_to_linear(rgba_pixels[pixel_index * 4 + 0]),
			srgb_byte_to_linear(rgba_pixels[pixel_index * 4 + 1]),
			srgb_byte_to_linear(rgba_pixels[pixel_index * 4 + 2]));
	}
}

glm::vec3 CpuImage::sample_linear_repeat(glm::vec2 texture_coordinate) const
{
	if (linear_pixels.empty()) {
		return glm::vec3(1.0f);
	}
	// Nearest sample matches GL_NEAREST magnification on raster side
	float wrapped_u = texture_coordinate.x - std::floor(texture_coordinate.x);
	float wrapped_v = texture_coordinate.y - std::floor(texture_coordinate.y);
	int pixel_x = std::min(width - 1, static_cast<int>(wrapped_u * width));
	int pixel_y = std::min(height - 1, static_cast<int>(wrapped_v * height));
	return linear_pixels[static_cast<size_t>(pixel_y) * width + pixel_x];
}

GLuint upload_image_to_gl(const CpuImage &image_data)
{
	GLuint texture_id = 0;
	glGenTextures(1, &texture_id);
	glBindTexture(GL_TEXTURE_2D, texture_id);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	// Mipmaps stop far ground shimmering, nearest magnification keeps chunky texels up close
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	// Anisotropic filtering keeps steep floors and long walls from shimmering as camera moves
	const GLenum anisotropy_parameter = 0x84FE, max_anisotropy_query = 0x84FF;
	static const bool anisotropy_supported = glfwExtensionSupported("GL_EXT_texture_filter_anisotropic") != 0;
	if (anisotropy_supported) {
		GLfloat max_anisotropy = 1.0f;
		glGetFloatv(max_anisotropy_query, &max_anisotropy);
		glTexParameterf(GL_TEXTURE_2D, anisotropy_parameter, std::min(8.0f, max_anisotropy));
	}
	// sRGB storage so shaders read linear values
	glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, image_data.width, image_data.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, image_data.rgba_pixels.data());
	glGenerateMipmap(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, 0);
	return texture_id;
}

void TextureLibrary::register_image(const std::string &texture_name, const std::function<std::shared_ptr<CpuImage>()> &paint_source)
{
	std::shared_ptr<CpuImage> image_data;
	if (!export_folder.empty()) {
		// Export always paints, so saved files are the generated look
		image_data = paint_source();
		std::string file_path = export_folder + "/" + texture_name + ".png";
		if (!stbi_write_png(file_path.c_str(), image_data->width, image_data->height, 4, image_data->rgba_pixels.data(), image_data->width * 4)) {
			std::cerr << "Could not write " << file_path << std::endl;
		}
	} else {
		// Custom design area: textures/<name>.png is used when present, and only then is nothing painted
		image_data = load_png_override(texture_name);
		if (!image_data) image_data = paint_source();
	}
	image_data->build_linear_table();
	LibraryTexture library_entry;
	library_entry.cpu_image = image_data;
	library_entry.gl_texture_id = upload_image_to_gl(*image_data);
	textures_by_name[texture_name] = library_entry;
}

const LibraryTexture &TextureLibrary::get(const std::string &texture_name) const
{
	auto found_entry = textures_by_name.find(texture_name);
	if (found_entry == textures_by_name.end()) {
		return textures_by_name.at("plain");
	}
	return found_entry->second;
}

void TextureLibrary::release_all()
{
	for (auto &named_entry : textures_by_name) {
		glDeleteTextures(1, &named_entry.second.gl_texture_id);
	}
	textures_by_name.clear();
}

// Flat painted style to match character atlas: few tones, crisp shapes, no per pixel noise
void TextureLibrary::create_all_textures()
{
	const int texture_size = 128;
	auto band = [](float value, float threshold) { return value > threshold ? 1.0f : 0.0f; };

	register_image("plain", paint_image(8, [](int, int, float, float) {
		return glm::vec3(1.0f);
	}));

	// Two tone wind ripples with a thin highlight on each crest, odd pebble
	register_image("sand", paint_image(texture_size, [&](int pixel_x, int pixel_y, float coordinate_u, float coordinate_v) {
		float ripple_phase = coordinate_v * 7.0f + tiling_noise(coordinate_u * 3.0f, coordinate_v * 3.0f, 3, 11U) * 1.2f;
		float ripple_position = ripple_phase - std::floor(ripple_phase);
		glm::vec3 base_colour(0.92f, 0.7f, 0.55f);
		glm::vec3 shade_colour(0.85f, 0.62f, 0.49f);
		glm::vec3 crest_colour(0.97f, 0.79f, 0.64f);
		glm::vec3 painted = ripple_position < 0.45f ? base_colour : shade_colour;
		if (ripple_position > 0.42f && ripple_position < 0.47f) painted = crest_colour;
		if ((hash_combine_coordinates(pixel_x / 3, pixel_y / 3, 5U, 1U) & 0x3ff) == 7) painted = glm::vec3(0.62f, 0.45f, 0.38f);
		return painted;
	}));

	// Pale snow with soft blue drift shadows and sparse two pixel glints
	register_image("snow", paint_image(texture_size, [&](int pixel_x, int pixel_y, float coordinate_u, float coordinate_v) {
		float drift_value = tiling_noise(coordinate_u * 4.0f, coordinate_v * 4.0f, 4, 21U);
		glm::vec3 painted = glm::mix(glm::vec3(0.88f, 0.91f, 0.97f), glm::vec3(0.78f, 0.83f, 0.94f), band(drift_value, 0.62f));
		if ((hash_combine_coordinates(pixel_x / 2, pixel_y / 2, 22U, 1U) & 0x1ff) == 3) painted = glm::vec3(1.0f);
		return painted;
	}));

	// Dark soil carpeted with small red flower heads, so far ground reads as more field
	register_image("flower_soil", paint_image(texture_size, [&](int pixel_x, int pixel_y, float coordinate_u, float coordinate_v) {
		float clump_value = tiling_noise(coordinate_u * 10.0f, coordinate_v * 10.0f, 10, 31U);
		glm::vec3 painted = glm::mix(glm::vec3(0.2f, 0.05f, 0.06f), glm::vec3(0.13f, 0.03f, 0.04f), band(clump_value, 0.55f));
		uint32_t head_hash = hash_combine_coordinates(pixel_x / 4, pixel_y / 4, 33U, 1U);
		int local_x = pixel_x % 4, local_y = pixel_y % 4;
		bool is_head_cell = (head_hash & 3) != 0;
		bool is_head_pixel = (local_x == 1 || local_x == 2) && (local_y == 1 || local_y == 2);
		bool is_petal_tip = (local_x == 1 && local_y == 0) || (local_x == 3 && local_y == 2) || (local_x == 0 && local_y == 1);
		if (is_head_cell && is_head_pixel) painted = (head_hash & 16) ? glm::vec3(0.62f, 0.07f, 0.06f) : glm::vec3(0.5f, 0.05f, 0.05f);
		else if (is_head_cell && is_petal_tip && (head_hash & 8)) painted = glm::vec3(0.42f, 0.05f, 0.05f);
		return painted;
	}));

	// Pool floor tiles seen through water, with bright wavy caustic lines painted over
	// Pool floor: cream tiles with dark grout, water above tints them teal. Faint caustic net drawn on top
	register_image("pool_tiles", paint_image(texture_size, [&](int pixel_x, int pixel_y, float coordinate_u, float coordinate_v) {
		int tile_x = pixel_x % 16, tile_y = pixel_y % 16;
		glm::vec3 painted = ((pixel_x / 16 + pixel_y / 16) % 3) == 0 ? glm::vec3(0.9f, 0.88f, 0.8f) : glm::vec3(0.94f, 0.92f, 0.84f);
		if (tile_x == 0 || tile_y == 0) painted = glm::vec3(0.5f, 0.52f, 0.47f);
		float wave_a = std::sin((coordinate_u * 3.0f + std::sin(coordinate_v * 6.2831853f * 2.0f) * 0.12f) * 6.2831853f * 2.0f);
		float wave_b = std::sin((coordinate_v * 3.0f + std::sin(coordinate_u * 6.2831853f * 2.0f) * 0.12f) * 6.2831853f * 2.0f);
		// Thin bright lines where either wave crosses zero, reads as a caustic net
		if (std::fabs(wave_a) < 0.07f || std::fabs(wave_b) < 0.07f) painted = glm::min(painted * 1.12f, glm::vec3(1.0f));
		return painted;
	}));

	// Small square cream tiles for pool rooms, faint variation between tiles
	register_image("cream_tiles", paint_image(texture_size, [&](int pixel_x, int pixel_y, float, float) {
		int tile_x = pixel_x % 16, tile_y = pixel_y % 16;
		if (tile_x == 0 || tile_y == 0) return glm::vec3(0.72f, 0.72f, 0.66f);
		uint32_t tile_hash = hash_unsigned_32((pixel_x / 16) * 31 + (pixel_y / 16) * 977);
		glm::vec3 tile_colour = (tile_hash & 7) == 0 ? glm::vec3(0.86f, 0.85f, 0.75f) : glm::vec3(0.9f, 0.89f, 0.8f);
		if (tile_x == 1 || tile_y == 15) tile_colour *= 1.03f;
		return tile_colour;
	}));

	// Long wall tiles with grout and a painted damp stain toward bottom
	register_image("wall_tiles", paint_image(texture_size, [&](int pixel_x, int pixel_y, float coordinate_u, float coordinate_v) {
		int row_index = pixel_y / 16;
		int brick_x = (pixel_x + (row_index % 2) * 16) % 32;
		if (brick_x < 2 || pixel_y % 16 < 2) return glm::vec3(0.52f, 0.57f, 0.5f);
		float stain_value = tiling_noise(coordinate_u * 3.0f, coordinate_v * 3.0f, 3, 51U);
		glm::vec3 tile_colour = (hash_unsigned_32(row_index * 31 + (pixel_x + (row_index % 2) * 16) / 32) & 3) == 0 ? glm::vec3(0.7f, 0.76f, 0.66f) : glm::vec3(0.74f, 0.8f, 0.7f);
		return glm::mix(tile_colour, tile_colour * 0.85f, band(stain_value, 0.68f));
	}));

	// Planks in three tones with dark gaps and a few knots
	register_image("wood_floor", paint_image(texture_size, [&](int pixel_x, int pixel_y, float, float) {
		int plank_index = pixel_y / 16;
		int plank_offset = (plank_index * 37) % 96;
		bool is_gap = (pixel_y % 16) < 1 || ((pixel_x + plank_offset) % 96) < 1;
		if (is_gap) return glm::vec3(0.25f, 0.15f, 0.11f);
		const glm::vec3 plank_tones[3] = { glm::vec3(0.62f, 0.41f, 0.28f), glm::vec3(0.56f, 0.36f, 0.25f), glm::vec3(0.66f, 0.45f, 0.31f) };
		glm::vec3 plank_colour = plank_tones[hash_unsigned_32(plank_index * 7 + (pixel_x + plank_offset) / 96) % 3];
		int grain_line = (pixel_y % 16 == 6 && ((pixel_x + plank_index * 11) % 23) > 8) ? 1 : 0;
		glm::vec2 knot_offset(static_cast<float>((pixel_x + plank_offset) % 96) - 48.0f, static_cast<float>(pixel_y % 16) - 8.0f);
		bool is_knot = (plank_index % 3 == 1) && glm::length(knot_offset * glm::vec2(0.6f, 1.0f)) < 2.5f;
		if (is_knot) return glm::vec3(0.4f, 0.25f, 0.17f);
		return grain_line ? plank_colour * 0.9f : plank_colour;
	}));

	// Soft stripes with a small pixel rabbit motif, a nod to hoodie on character
	register_image("wallpaper", paint_image(texture_size, [&](int pixel_x, int pixel_y, float, float) {
		const char *rabbit_rows[6] = { "0100100", "0100100", "0111100", "1111110", "0111110", "0110110" };
		int cell_x = pixel_x % 32, cell_y = pixel_y % 32;
		int motif_x = cell_x - 12, motif_y = cell_y - 13;
		bool shifted_row = ((pixel_y / 32) % 2) == 1;
		if (shifted_row) motif_x = ((pixel_x + 16) % 32) - 12;
		if (motif_x >= 0 && motif_x < 7 && motif_y >= 0 && motif_y < 6 && rabbit_rows[5 - motif_y][motif_x] == '1') {
			return glm::vec3(0.78f, 0.74f, 0.72f);
		}
		// Dusty muted tones so room feels old and quiet at dusk
		bool is_stripe = (pixel_x % 32) < 3;
		return is_stripe ? glm::vec3(0.58f, 0.52f, 0.54f) : glm::vec3(0.68f, 0.63f, 0.63f);
	}));

	// One flat colour, same as wallpaper ground
	register_image("rug", paint_image(texture_size, [&](int, int, float, float) {
		return glm::vec3(0.68f, 0.63f, 0.63f);
	}));

	// Three crisp strata tones with thin dark crack lines
	register_image("rock_strata", paint_image(texture_size, [&](int pixel_x, int pixel_y, float coordinate_u, float coordinate_v) {
		float strata_phase = coordinate_v * 9.0f + tiling_noise(coordinate_u * 2.0f, coordinate_v * 2.0f, 2, 81U) * 0.8f;
		int strata_index = static_cast<int>(std::floor(strata_phase)) % 3;
		const glm::vec3 strata_tones[3] = { glm::vec3(0.88f, 0.54f, 0.4f), glm::vec3(0.8f, 0.47f, 0.35f), glm::vec3(0.93f, 0.62f, 0.47f) };
		glm::vec3 painted = strata_tones[(strata_index + 3) % 3];
		bool is_crack = (pixel_x % 41) == 0 && ((pixel_y / 9) % 3) == 1;
		return is_crack ? painted * 0.7f : painted;
	}));

	register_image("bark", paint_image(texture_size, [&](int pixel_x, int, float coordinate_u, float coordinate_v) {
		float streak_value = tiling_noise(coordinate_u * 16.0f, coordinate_v * 2.0f, 16, 91U);
		glm::vec3 painted = glm::mix(glm::vec3(0.24f, 0.22f, 0.26f), glm::vec3(0.16f, 0.15f, 0.19f), band(streak_value, 0.55f));
		return (pixel_x % 19) == 0 ? painted * 0.75f : painted;
	}));

	// Rough white plaster, faint blotches so big walls are not flat
	register_image("plaster", paint_image(texture_size, [&](int, int, float coordinate_u, float coordinate_v) {
		float blotch_value = tiling_noise(coordinate_u * 6.0f, coordinate_v * 6.0f, 6, 211U);
		float grain_value = tiling_noise(coordinate_u * 24.0f, coordinate_v * 24.0f, 24, 223U);
		return glm::vec3(0.9f + 0.05f * blotch_value + 0.04f * grain_value);
	}));

	register_image("stone", paint_image(texture_size, [&](int, int, float coordinate_u, float coordinate_v) {
		float lichen_value = tiling_noise(coordinate_u * 5.0f, coordinate_v * 5.0f, 5, 101U);
		glm::vec3 painted = glm::vec3(0.64f, 0.66f, 0.7f);
		if (lichen_value > 0.7f) painted = glm::vec3(0.58f, 0.62f, 0.56f);
		else if (lichen_value < 0.25f) painted = glm::vec3(0.58f, 0.6f, 0.65f);
		return painted;
	}));

	register_image("door_wood", paint_image(texture_size, [&](int, int, float coordinate_u, float coordinate_v) {
		glm::vec3 base_colour(0.93f, 0.91f, 0.96f);
		bool is_edge_line = coordinate_u < 0.03f || coordinate_u > 0.97f || coordinate_v < 0.015f || coordinate_v > 0.985f;
		return is_edge_line ? base_colour * 0.82f : base_colour;
	}));

	// Retro desktop on CRT: teal background, icons, one open window, grey taskbar, faint scanlines
	register_image("crt_screen", paint_image(texture_size, [&](int pixel_x, int pixel_y, float, float) {
		int row_from_top = 127 - pixel_y;
		glm::vec3 painted(0.1f, 0.5f, 0.52f);
		if (row_from_top >= 116) painted = glm::vec3(0.75f, 0.74f, 0.72f);
		if (row_from_top >= 118 && row_from_top <= 125 && pixel_x >= 2 && pixel_x <= 18) painted = glm::vec3(0.86f, 0.85f, 0.83f);
		for (int icon_index = 0; icon_index < 3; ++icon_index) {
			int icon_top = 6 + icon_index * 22;
			if (pixel_x >= 6 && pixel_x <= 17 && row_from_top >= icon_top && row_from_top <= icon_top + 10) {
				painted = icon_index == 0 ? glm::vec3(0.95f, 0.85f, 0.4f) : (icon_index == 1 ? glm::vec3(0.85f, 0.88f, 0.92f) : glm::vec3(0.55f, 0.75f, 0.95f));
			}
			if (pixel_x >= 4 && pixel_x <= 19 && row_from_top == icon_top + 14) painted = glm::vec3(0.9f);
		}
		bool in_window = pixel_x >= 34 && pixel_x <= 118 && row_from_top >= 20 && row_from_top <= 96;
		if (in_window) {
			painted = glm::vec3(0.78f, 0.77f, 0.75f);
			if (row_from_top <= 28) painted = glm::vec3(0.12f, 0.16f, 0.55f);
			if (row_from_top <= 28 && pixel_x >= 108 && pixel_x <= 115 && row_from_top >= 22 && row_from_top <= 27) painted = glm::vec3(0.78f, 0.77f, 0.75f);
			bool in_page = pixel_x >= 38 && pixel_x <= 114 && row_from_top >= 34 && row_from_top <= 92;
			if (in_page) {
				painted = glm::vec3(0.98f);
				// Lines of text as short dark dashes
				if ((row_from_top - 38) % 6 == 0 && row_from_top <= 86 && ((pixel_x * 7 + row_from_top * 3) % 29) < 22 && pixel_x <= 104) painted = glm::vec3(0.25f);
			}
		}
		if ((pixel_y % 3) == 0) painted *= 0.88f;
		return painted;
	}));

	register_image("petal", paint_image(texture_size, [&](int, int, float coordinate_u, float) {
		return std::fabs(coordinate_u - 0.5f) < 0.04f ? glm::vec3(0.8f, 0.05f, 0.05f) : glm::vec3(0.95f, 0.08f, 0.06f);
	}));
}
