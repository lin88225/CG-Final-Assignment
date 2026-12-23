#include "texture_library.h"

#include <core/hash_noise.h>
#include <core/resource_paths.h>

#include <GLFW/glfw3.h>
#include <stb_image.h>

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

// Textures I drew by hand, each one is a PNG of the same name in textures folder
const char *const png_texture_names[] = { "sand", "snow", "wood_floor", "wallpaper", "rock_strata", "bark", "stone", "crt_screen" };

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

std::shared_ptr<CpuImage> paint_image(int image_size, const PixelPainter &painter)
{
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
}

// Plain white square, stands in for a PNG that is missing so a world still draws
std::shared_ptr<CpuImage> make_white_image()
{
	auto image_data = std::make_shared<CpuImage>();
	image_data->width = 8;
	image_data->height = 8;
	image_data->rgba_pixels.assign(8 * 8 * 4, 255);
	return image_data;
}

std::shared_ptr<CpuImage> load_texture_png(const std::string &texture_name)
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
	// PNG rows run top to bottom and OpenGL texture rows run bottom to top, so rows are copied in reverse to keep the picture upright
	image_data->rgba_pixels.resize(static_cast<size_t>(image_width) * image_height * 4);
	const size_t row_byte_count = static_cast<size_t>(image_width) * 4;
	for (int row_index = 0; row_index < image_height; ++row_index) {
		const uint8_t *source_row = loaded_pixels + static_cast<size_t>(image_height - 1 - row_index) * row_byte_count;
		std::copy(source_row, source_row + row_byte_count, image_data->rgba_pixels.begin() + static_cast<size_t>(row_index) * row_byte_count);
	}
	stbi_image_free(loaded_pixels);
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

void TextureLibrary::register_image(const std::string &texture_name, std::shared_ptr<CpuImage> image_data)
{
	image_data->build_linear_table();
	LibraryTexture library_entry;
	library_entry.cpu_image = image_data;
	library_entry.gl_texture_id = upload_image_to_gl(*image_data);
	textures_by_name[texture_name] = library_entry;
}

// Drawn textures load from PNG files, the rest are painted in code below
void TextureLibrary::create_all_textures()
{
	for (const char *texture_name : png_texture_names) {
		std::shared_ptr<CpuImage> image_data = load_texture_png(texture_name);
		if (!image_data) {
			std::cerr << "Missing texture textures/" << texture_name << ".png, using plain white" << std::endl;
			image_data = make_white_image();
		}
		register_image(texture_name, image_data);
	}

	const int texture_size = 128;
	auto band = [](float value, float threshold) { return value > threshold ? 1.0f : 0.0f; };
	auto register_painted_image = [&](const char *texture_name, std::shared_ptr<CpuImage> image_data) { register_image(texture_name, image_data); };

	register_painted_image("plain", paint_image(8, [](int, int, float, float) {
		return glm::vec3(1.0f);
	}));

	// Dark soil carpeted with small red flower heads, so far ground reads as more field
	register_painted_image("flower_soil", paint_image(texture_size, [&](int pixel_x, int pixel_y, float coordinate_u, float coordinate_v) {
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
	register_painted_image("pool_tiles", paint_image(texture_size, [&](int pixel_x, int pixel_y, float coordinate_u, float coordinate_v) {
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
	register_painted_image("cream_tiles", paint_image(texture_size, [&](int pixel_x, int pixel_y, float, float) {
		int tile_x = pixel_x % 16, tile_y = pixel_y % 16;
		if (tile_x == 0 || tile_y == 0) return glm::vec3(0.72f, 0.72f, 0.66f);
		uint32_t tile_hash = hash_unsigned_32((pixel_x / 16) * 31 + (pixel_y / 16) * 977);
		glm::vec3 tile_colour = (tile_hash & 7) == 0 ? glm::vec3(0.86f, 0.85f, 0.75f) : glm::vec3(0.9f, 0.89f, 0.8f);
		if (tile_x == 1 || tile_y == 15) tile_colour *= 1.03f;
		return tile_colour;
	}));

	// Long wall tiles with grout and a painted damp stain toward bottom
	register_painted_image("wall_tiles", paint_image(texture_size, [&](int pixel_x, int pixel_y, float coordinate_u, float coordinate_v) {
		int row_index = pixel_y / 16;
		int brick_x = (pixel_x + (row_index % 2) * 16) % 32;
		if (brick_x < 2 || pixel_y % 16 < 2) return glm::vec3(0.52f, 0.57f, 0.5f);
		float stain_value = tiling_noise(coordinate_u * 3.0f, coordinate_v * 3.0f, 3, 51U);
		glm::vec3 tile_colour = (hash_unsigned_32(row_index * 31 + (pixel_x + (row_index % 2) * 16) / 32) & 3) == 0 ? glm::vec3(0.7f, 0.76f, 0.66f) : glm::vec3(0.74f, 0.8f, 0.7f);
		return glm::mix(tile_colour, tile_colour * 0.85f, band(stain_value, 0.68f));
	}));

	// One flat colour, same as wallpaper ground
	register_painted_image("rug", paint_image(texture_size, [&](int, int, float, float) {
		return glm::vec3(0.68f, 0.63f, 0.63f);
	}));

	// Rough white plaster, faint blotches so big walls are not flat
	register_painted_image("plaster", paint_image(texture_size, [&](int, int, float coordinate_u, float coordinate_v) {
		float blotch_value = tiling_noise(coordinate_u * 6.0f, coordinate_v * 6.0f, 6, 211U);
		float grain_value = tiling_noise(coordinate_u * 24.0f, coordinate_v * 24.0f, 24, 223U);
		return glm::vec3(0.9f + 0.05f * blotch_value + 0.04f * grain_value);
	}));

	register_painted_image("door_wood", paint_image(texture_size, [&](int, int, float coordinate_u, float coordinate_v) {
		glm::vec3 base_colour(0.93f, 0.91f, 0.96f);
		bool is_edge_line = coordinate_u < 0.03f || coordinate_u > 0.97f || coordinate_v < 0.015f || coordinate_v > 0.985f;
		return is_edge_line ? base_colour * 0.82f : base_colour;
	}));

	register_painted_image("petal", paint_image(texture_size, [&](int, int, float coordinate_u, float) {
		return std::fabs(coordinate_u - 0.5f) < 0.04f ? glm::vec3(0.8f, 0.05f, 0.05f) : glm::vec3(0.95f, 0.08f, 0.06f);
	}));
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
