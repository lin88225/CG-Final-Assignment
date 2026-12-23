#include "texture_library.h"

#include <core/resource_paths.h>

#include <GLFW/glfw3.h>
#include <stb_image.h>

#include <cmath>
#include <iostream>
#include <algorithm>

namespace {

float srgb_byte_to_linear(uint8_t srgb_value)
{
	float normalised_value = srgb_value / 255.0f;
	return normalised_value <= 0.04045f ? normalised_value / 12.92f : std::pow((normalised_value + 0.055f) / 1.055f, 2.4f);
}

// Every texture the worlds ask for by name, each one is a PNG of the same name in textures folder
const char *const texture_names[] = { "plain", "sand", "snow", "flower_soil", "pool_tiles", "cream_tiles", "wall_tiles", "wood_floor", "wallpaper",
	"rug", "rock_strata", "bark", "plaster", "stone", "door_wood", "crt_screen", "petal" };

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
	image_data->rgba_pixels.assign(loaded_pixels, loaded_pixels + static_cast<size_t>(image_width) * image_height * 4);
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

void TextureLibrary::create_all_textures()
{
	for (const char *texture_name : texture_names) {
		std::shared_ptr<CpuImage> image_data = load_texture_png(texture_name);
		if (!image_data) {
			std::cerr << "Missing texture textures/" << texture_name << ".png, using plain white" << std::endl;
			image_data = make_white_image();
		}
		image_data->build_linear_table();
		LibraryTexture library_entry;
		library_entry.cpu_image = image_data;
		library_entry.gl_texture_id = upload_image_to_gl(*image_data);
		textures_by_name[texture_name] = library_entry;
	}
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
