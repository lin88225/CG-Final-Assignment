#include "text_overlay.h"

#include <render/shader.h>
#include <core/resource_paths.h>

#include <cctype>
#include <map>

namespace {

// Each glyph is five rows of three pixels, 1 means filled
const std::map<char, const char *> glyph_rows = {
	{ '0', "111101101101111" }, { '1', "010110010010111" }, { '2', "111001111100111" }, { '3', "111001111001111" },
	{ '4', "101101111001001" }, { '5', "111100111001111" }, { '6', "111100111101111" }, { '7', "111001010010010" },
	{ '8', "111101111101111" }, { '9', "111101111001111" },
	{ 'A', "010101111101101" }, { 'B', "110101110101110" }, { 'C', "011100100100011" }, { 'D', "110101101101110" },
	{ 'E', "111100110100111" }, { 'F', "111100110100100" }, { 'G', "011100101101011" }, { 'H', "101101111101101" },
	{ 'I', "111010010010111" }, { 'J', "001001001101010" }, { 'K', "101101110101101" }, { 'L', "100100100100111" },
	{ 'M', "101111111101101" }, { 'N', "110101101101101" }, { 'O', "010101101101010" }, { 'P', "110101110100100" },
	{ 'Q', "010101101110011" }, { 'R', "110101110101101" }, { 'S', "011100010001110" }, { 'T', "111010010010010" },
	{ 'U', "101101101101111" }, { 'V', "101101101101010" }, { 'W', "101101111111101" }, { 'X', "101101010101101" },
	{ 'Y', "101101010010010" }, { 'Z', "111001010100111" },
	{ '.', "000000000000010" }, { ':', "000010000010000" }, { '/', "001001010100100" }, { '%', "101001010100101" },
	{ '(', "010100100100010" }, { ')', "010001001001010" }, { '+', "000010111010000" }, { '=', "000111000111000" },
};

}

void TextOverlay::initialise()
{
	program_id = LoadShadersFromFile(resolve_resource_path("shader/text.vert").c_str(), resolve_resource_path("shader/text.frag").c_str());
	window_size_location = glGetUniformLocation(program_id, "window_size");
	text_colour_location = glGetUniformLocation(program_id, "text_colour");
	glGenVertexArrays(1, &vertex_array_id);
	glBindVertexArray(vertex_array_id);
	glGenBuffers(1, &vertex_buffer_id);
	glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer_id);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(glm::vec2), nullptr);
	glBindVertexArray(0);
}

void TextOverlay::begin_frame()
{
	quad_vertices.clear();
}

void TextOverlay::add_text(const std::string &text, glm::vec2 top_left_pixel, float pixel_scale)
{
	glm::vec2 pen_position = top_left_pixel;
	for (char raw_character : text) {
		if (raw_character == '\n') {
			pen_position = glm::vec2(top_left_pixel.x, pen_position.y + 7.0f * pixel_scale);
			continue;
		}
		char glyph_key = static_cast<char>(std::toupper(static_cast<unsigned char>(raw_character)));
		auto found_glyph = glyph_rows.find(glyph_key);
		if (found_glyph != glyph_rows.end()) {
			const char *rows = found_glyph->second;
			for (int row_index = 0; row_index < 5; ++row_index) {
				for (int column_index = 0; column_index < 3; ++column_index) {
					if (rows[row_index * 3 + column_index] != '1') continue;
					glm::vec2 cell_corner = pen_position + glm::vec2(column_index, row_index) * pixel_scale;
					glm::vec2 far_corner = cell_corner + glm::vec2(pixel_scale);
					quad_vertices.insert(quad_vertices.end(), {
						cell_corner, glm::vec2(far_corner.x, cell_corner.y), far_corner,
						cell_corner, far_corner, glm::vec2(cell_corner.x, far_corner.y) });
				}
			}
		}
		pen_position.x += 4.0f * pixel_scale;
	}
}

void TextOverlay::draw(int window_width, int window_height, glm::vec4 text_colour)
{
	if (quad_vertices.empty()) {
		return;
	}
	glUseProgram(program_id);
	glUniform2f(window_size_location, static_cast<float>(window_width), static_cast<float>(window_height));
	glBindVertexArray(vertex_array_id);
	glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer_id);
	glBufferData(GL_ARRAY_BUFFER, quad_vertices.size() * sizeof(glm::vec2), quad_vertices.data(), GL_STREAM_DRAW);
	// Dark offset copy first so text reads on bright sky
	std::vector<glm::vec2> shadow_vertices(quad_vertices);
	glUniform4f(text_colour_location, 0.0f, 0.0f, 0.0f, 1.0f);
	for (glm::vec2 &shadow_vertex : shadow_vertices) shadow_vertex += glm::vec2(2.0f, 2.0f);
	glBufferData(GL_ARRAY_BUFFER, shadow_vertices.size() * sizeof(glm::vec2), shadow_vertices.data(), GL_STREAM_DRAW);
	glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(shadow_vertices.size()));
	glUniform4fv(text_colour_location, 1, &text_colour[0]);
	glBufferData(GL_ARRAY_BUFFER, quad_vertices.size() * sizeof(glm::vec2), quad_vertices.data(), GL_STREAM_DRAW);
	glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(quad_vertices.size()));
	glBindVertexArray(0);
}

void TextOverlay::release()
{
	glDeleteBuffers(1, &vertex_buffer_id);
	glDeleteVertexArrays(1, &vertex_array_id);
	glDeleteProgram(program_id);
}
