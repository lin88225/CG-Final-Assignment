#include "dialogue_bubble.h"
#include "pixel_font_data.h"

#include <render/shader.h>
#include <core/resource_paths.h>

#include <algorithm>
#include <cmath>

namespace {

// All sizes below are in ui pixels, each one covers ui_pixel_size window pixels
const int bubble_width = 360;
const int bubble_height = 82;
const int bubble_padding_x = 26;
const int bubble_padding_top = 17;
const int bubble_margin_bottom = 16;
const int text_line_height = 17;
const int corner_radius = 16;
// How far top and bottom edges sag at ends, gives pillow look
const float edge_sag = 4.0f;
// How far left and right sides pull in at top and bottom
const float side_pinch = 6.0f;

const glm::vec4 bubble_cream(0.99f, 0.965f, 0.87f, 0.97f);
const glm::vec4 bubble_shadow(0.1f, 0.07f, 0.06f, 0.28f);
const glm::vec4 text_brown(0.43f, 0.33f, 0.25f, 1.0f);
const glm::vec4 name_text_cream(1.0f, 0.98f, 0.92f, 1.0f);
const glm::vec4 arrow_orange(0.95f, 0.62f, 0.28f, 1.0f);
const glm::vec4 heading_orange(0.82f, 0.45f, 0.2f, 1.0f);
const glm::vec4 rule_tan(0.8f, 0.68f, 0.52f, 1.0f);

// Controls card sizes, also in ui pixels
const int controls_card_width = 470;
const int controls_card_padding_x = 28;
const int controls_card_padding_top = 20;
const int controls_card_column_gap = 18;
const int controls_card_heading_height = 22;
const int controls_card_row_height = 14;
const int controls_card_footer_height = 34;

const PixelGlyph *find_glyph(char character)
{
	int glyph_index = static_cast<unsigned char>(character) - pixel_font_first_code;
	if (glyph_index < 0 || glyph_index >= pixel_font_glyph_count) {
		glyph_index = '?' - pixel_font_first_code;
	}
	return &pixel_font_glyphs[glyph_index];
}

float ease_out_back(float amount)
{
	const float overshoot = 1.7f;
	float shifted = amount - 1.0f;
	return 1.0f + (overshoot + 1.0f) * shifted * shifted * shifted + overshoot * shifted * shifted;
}

}

void DialogueBubble::initialise()
{
	program_id = LoadShadersFromFile(resolve_resource_path("shader/ui.vert").c_str(), resolve_resource_path("shader/ui.frag").c_str());
	window_size_location = glGetUniformLocation(program_id, "window_size");
	glGenVertexArrays(1, &vertex_array_id);
	glBindVertexArray(vertex_array_id);
	glGenBuffers(1, &vertex_buffer_id);
	glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer_id);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UiVertex), reinterpret_cast<void *>(offsetof(UiVertex, pixel_position)));
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(UiVertex), reinterpret_cast<void *>(offsetof(UiVertex, colour)));
	glBindVertexArray(0);
}

int DialogueBubble::measure_text_width(const std::string &text)
{
	int width_in_pixels = 0;
	for (char character : text) {
		width_in_pixels += find_glyph(character)->advance_pixels;
	}
	return width_in_pixels;
}

int DialogueBubble::line_width_limit()
{
	return bubble_width - 2 * bubble_padding_x;
}

void DialogueBubble::add_rectangle(glm::vec2 top_left, glm::vec2 size, glm::vec4 colour)
{
	glm::vec2 near_corner = top_left * ui_pixel_size;
	glm::vec2 far_corner = (top_left + size) * ui_pixel_size;
	ui_vertices.insert(ui_vertices.end(), {
		{ near_corner, colour }, { glm::vec2(far_corner.x, near_corner.y), colour }, { far_corner, colour },
		{ near_corner, colour }, { far_corner, colour }, { glm::vec2(near_corner.x, far_corner.y), colour } });
}

void DialogueBubble::add_text(const std::string &text, int character_limit, glm::vec2 top_left, glm::vec4 colour, float shear_per_row)
{
	glm::vec2 pen_position = top_left;
	int characters_drawn = 0;
	for (char character : text) {
		if (characters_drawn >= character_limit) break;
		characters_drawn++;
		if (character == '\n') {
			pen_position = glm::vec2(top_left.x, pen_position.y + text_line_height);
			continue;
		}
		const PixelGlyph *glyph = find_glyph(character);
		for (int row_index = 0; row_index < pixel_font_cell_height; ++row_index) {
			uint16_t row_bits = glyph->row_bits[row_index];
			if (row_bits == 0) continue;
			float row_shift = std::round((row_index - pixel_font_cell_height * 0.5f) * -shear_per_row);
			// Runs of filled pixels become one quad each, keeps vertex count low
			int column_index = 0;
			while (column_index < 16) {
				if (!(row_bits & (1u << column_index))) { column_index++; continue; }
				int run_start = column_index;
				while (column_index < 16 && (row_bits & (1u << column_index))) column_index++;
				add_rectangle(pen_position + glm::vec2(run_start + row_shift, row_index), glm::vec2(column_index - run_start, 1.0f), colour);
			}
		}
		pen_position.x += glyph->advance_pixels;
	}
}

void DialogueBubble::draw(const DialogueBubbleContent &content, int framebuffer_width, int framebuffer_height)
{
	if (content.appear_amount <= 0.0f) {
		return;
	}
	ui_vertices.clear();
	ui_pixel_size = std::max(1.0f, std::floor(framebuffer_height / 320.0f));
	glm::vec2 ui_canvas_size = glm::vec2(framebuffer_width, framebuffer_height) / ui_pixel_size;

	// Bubble grows from its centre with a small overshoot, like it pops open
	float pop_scale = ease_out_back(std::clamp(content.appear_amount, 0.0f, 1.0f));
	int shown_width = std::max(8, static_cast<int>(std::round(bubble_width * pop_scale)));
	int shown_height = std::max(4, static_cast<int>(std::round(bubble_height * pop_scale)));
	glm::vec2 bubble_centre(std::floor(ui_canvas_size.x * 0.5f), ui_canvas_size.y - bubble_margin_bottom - bubble_height * 0.5f);
	float bubble_left = std::floor(bubble_centre.x - shown_width * 0.5f);
	float bubble_top = std::floor(bubble_centre.y - shown_height * 0.5f);

	add_pillow_rows(glm::vec2(bubble_left, bubble_top + 3.0f), glm::vec2(shown_width, shown_height), pop_scale, bubble_shadow);
	add_pillow_rows(glm::vec2(bubble_left, bubble_top), glm::vec2(shown_width, shown_height), pop_scale, bubble_cream);

	if (content.appear_amount >= 0.98f) {
		glm::vec2 text_origin(bubble_left + bubble_padding_x, bubble_top + bubble_padding_top);
		add_text(content.full_text, content.visible_character_count, text_origin, text_brown, 0.0f);

		// Name tag: tilted pill sitting on top left edge
		if (!content.speaker_name.empty()) {
			add_name_tag(content.speaker_name, glm::vec2(bubble_left + 22.0f, bubble_top - 11.0f), glm::vec4(content.name_tag_colour, 1.0f));
		}

		// Arrow bobs once text is complete, tells player bubble is waiting
		if (content.show_continue_arrow) {
			float bob_offset = std::sin(content.time_seconds * 6.0f) > 0.0f ? 0.0f : 2.0f;
			glm::vec2 arrow_top(bubble_centre.x, bubble_top + bubble_height - 13.0f + bob_offset);
			for (int row_index = 0; row_index < 6; ++row_index) {
				float half_span = 6.0f - row_index;
				add_rectangle(arrow_top + glm::vec2(-half_span, row_index), glm::vec2(half_span * 2.0f, 1.0f), arrow_orange);
			}
		}
	}

	submit_vertices(framebuffer_width, framebuffer_height);
}

void DialogueBubble::submit_vertices(int framebuffer_width, int framebuffer_height)
{
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDisable(GL_DEPTH_TEST);
	glUseProgram(program_id);
	glUniform2f(window_size_location, static_cast<float>(framebuffer_width), static_cast<float>(framebuffer_height));
	glBindVertexArray(vertex_array_id);
	glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer_id);
	glBufferData(GL_ARRAY_BUFFER, ui_vertices.size() * sizeof(UiVertex), ui_vertices.data(), GL_STREAM_DRAW);
	glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(ui_vertices.size()));
	glBindVertexArray(0);
	glDisable(GL_BLEND);
}

void DialogueBubble::add_feathered_row(float left, float right, float top, float height, glm::vec4 colour)
{
	// Each end fades over one window pixel, so edge is smooth and carries no stair steps
	float feather = 1.0f / ui_pixel_size;
	float inner_left = left + feather * 0.5f;
	float inner_right = right - feather * 0.5f;
	if (inner_right <= inner_left) return;
	glm::vec4 clear_colour(colour.r, colour.g, colour.b, 0.0f);
	auto add_gradient_quad = [&](float quad_left, float quad_right, glm::vec4 left_colour, glm::vec4 right_colour) {
		glm::vec2 top_left_corner = glm::vec2(quad_left, top) * ui_pixel_size;
		glm::vec2 bottom_right_corner = glm::vec2(quad_right, top + height) * ui_pixel_size;
		glm::vec2 top_right_corner(bottom_right_corner.x, top_left_corner.y);
		glm::vec2 bottom_left_corner(top_left_corner.x, bottom_right_corner.y);
		ui_vertices.insert(ui_vertices.end(), {
			{ top_left_corner, left_colour }, { top_right_corner, right_colour }, { bottom_right_corner, right_colour },
			{ top_left_corner, left_colour }, { bottom_right_corner, right_colour }, { bottom_left_corner, left_colour } });
	};
	add_gradient_quad(left - feather * 0.5f, inner_left, clear_colour, colour);
	add_gradient_quad(inner_left, inner_right, colour, colour);
	add_gradient_quad(inner_right, right + feather * 0.5f, colour, clear_colour);
}

void DialogueBubble::add_pillow_rows(glm::vec2 top_left, glm::vec2 size, float pop_scale, glm::vec4 colour)
{
	// Pillow shape, one span per window pixel row: rounded corners, pinched sides and sagging top and bottom edges
	float shown_width = size.x;
	float shown_height = size.y;
	float scaled_radius = corner_radius * pop_scale;
	float row_height = 1.0f / ui_pixel_size;
	int row_count = static_cast<int>(std::ceil(shown_height * ui_pixel_size));
	for (int row_index = 0; row_index < row_count; ++row_index) {
		float row_top = row_index * row_height;
		float row_bottom = std::min((row_index + 1) * row_height, shown_height);
		float row_centre = (row_top + row_bottom) * 0.5f;
		float distance_from_edge = std::min(row_centre, shown_height - row_centre);
		float corner_inset = 0.0f;
		if (distance_from_edge < scaled_radius) {
			float circle_offset = scaled_radius - distance_from_edge;
			corner_inset = scaled_radius - std::sqrt(std::max(0.0f, scaled_radius * scaled_radius - circle_offset * circle_offset));
		}
		float vertical_fraction = row_centre / shown_height * 2.0f - 1.0f;
		float pinch_inset = side_pinch * pop_scale * vertical_fraction * vertical_fraction;
		// Top and bottom edge sag: column is inside only where its sag is less than distance from edge
		float sag_limit = std::sqrt(std::clamp(distance_from_edge / (edge_sag * pop_scale + 1e-3f), 0.0f, 1.0f));
		float sag_inset = shown_width * 0.5f * (1.0f - sag_limit);
		float total_inset = std::max(corner_inset + pinch_inset, sag_inset);
		if (shown_width - 2.0f * total_inset <= 0.0f) continue;
		add_feathered_row(top_left.x + total_inset, top_left.x + shown_width - total_inset, top_left.y + row_top, row_bottom - row_top, colour);
	}
}

void DialogueBubble::add_name_tag(const std::string &tag_text, glm::vec2 top_left, glm::vec4 tag_colour)
{
	const int tag_height = 19;
	const float tag_shear = 0.22f;
	int tag_width = measure_text_width(tag_text) + 22;
	float tag_radius = tag_height * 0.5f;
	float row_height = 1.0f / ui_pixel_size;
	int row_count = static_cast<int>(std::ceil(tag_height * ui_pixel_size));
	for (int row_index = 0; row_index < row_count; ++row_index) {
		float row_top = row_index * row_height;
		float row_bottom = std::min((row_index + 1) * row_height, static_cast<float>(tag_height));
		float row_centre = (row_top + row_bottom) * 0.5f;
		float circle_offset = std::fabs(row_centre - tag_radius);
		float end_inset = tag_radius - std::sqrt(std::max(0.0f, tag_radius * tag_radius - circle_offset * circle_offset));
		float row_shift = (row_centre - tag_radius) * -tag_shear;
		add_feathered_row(top_left.x + end_inset + row_shift, top_left.x + tag_width - end_inset + row_shift, top_left.y + row_top, row_bottom - row_top, tag_colour);
	}
	add_text(tag_text, static_cast<int>(tag_text.size()), top_left + glm::vec2(11.0f, 1.0f), name_text_cream, tag_shear);
}

int DialogueBubble::controls_card_column_width()
{
	return (controls_card_width - 2 * controls_card_padding_x - controls_card_column_gap) / 2;
}

void DialogueBubble::draw_controls_card(const ControlsCardContent &content, int framebuffer_width, int framebuffer_height)
{
	if (content.appear_amount <= 0.0f) {
		return;
	}
	ui_vertices.clear();
	ui_pixel_size = std::max(1.0f, std::floor(framebuffer_height / 320.0f));
	glm::vec2 ui_canvas_size = glm::vec2(framebuffer_width, framebuffer_height) / ui_pixel_size;

	// Dim scene a little so card reads as paused
	add_rectangle(glm::vec2(0.0f), ui_canvas_size, glm::vec4(0.05f, 0.03f, 0.08f, 0.35f * std::clamp(content.appear_amount, 0.0f, 1.0f)));

	size_t row_count = std::max(content.left_column_rows.size(), content.right_column_rows.size());
	int card_height = controls_card_padding_top + controls_card_heading_height + static_cast<int>(row_count) * controls_card_row_height + controls_card_footer_height;
	float pop_scale = ease_out_back(std::clamp(content.appear_amount, 0.0f, 1.0f));
	int shown_width = std::max(8, static_cast<int>(std::round(controls_card_width * pop_scale)));
	int shown_height = std::max(4, static_cast<int>(std::round(card_height * pop_scale)));
	glm::vec2 card_centre = glm::floor(ui_canvas_size * 0.5f);
	float card_left = std::floor(card_centre.x - shown_width * 0.5f);
	float card_top = std::floor(card_centre.y - shown_height * 0.5f);
	add_pillow_rows(glm::vec2(card_left, card_top + 4.0f), glm::vec2(shown_width, shown_height), pop_scale, bubble_shadow);
	add_pillow_rows(glm::vec2(card_left, card_top), glm::vec2(shown_width, shown_height), pop_scale, bubble_cream);

	if (content.appear_amount >= 0.98f) {
		add_name_tag(content.title, glm::vec2(card_left + 22.0f, card_top - 11.0f), glm::vec4(content.title_colour, 1.0f));
		float column_top = card_top + controls_card_padding_top;
		float left_column_x = card_left + controls_card_padding_x;
		float right_column_x = left_column_x + controls_card_column_width() + controls_card_column_gap;
		auto add_column = [&](const std::string &heading, const std::vector<std::string> &rows, float column_x) {
			add_text(heading, static_cast<int>(heading.size()), glm::vec2(column_x, column_top), heading_orange, 0.0f);
			// Thin rule under heading, broken in two places so it looks hand drawn
			float rule_y = column_top + 15.0f;
			float rule_width = static_cast<float>(controls_card_column_width());
			add_rectangle(glm::vec2(column_x, rule_y), glm::vec2(std::floor(rule_width * 0.31f), 1.0f), rule_tan);
			add_rectangle(glm::vec2(column_x + std::floor(rule_width * 0.34f), rule_y), glm::vec2(std::floor(rule_width * 0.45f), 1.0f), rule_tan);
			add_rectangle(glm::vec2(column_x + std::floor(rule_width * 0.82f), rule_y), glm::vec2(std::floor(rule_width * 0.18f), 1.0f), rule_tan);
			float row_y = column_top + controls_card_heading_height;
			for (const std::string &row_text : rows) {
				add_text(row_text, static_cast<int>(row_text.size()), glm::vec2(column_x, row_y), text_brown, 0.0f);
				row_y += controls_card_row_height;
			}
		};
		add_column(content.left_column_heading, content.left_column_rows, left_column_x);
		add_column(content.right_column_heading, content.right_column_rows, right_column_x);

		// Footer prompt with same bobbing arrow as speech bubble
		float footer_y = card_top + card_height - controls_card_footer_height + 6.0f;
		int footer_width = measure_text_width(content.footer_text);
		float footer_x = std::floor(card_centre.x - footer_width * 0.5f);
		add_text(content.footer_text, static_cast<int>(content.footer_text.size()), glm::vec2(footer_x, footer_y), text_brown, 0.0f);
		float bob_offset = std::sin(content.time_seconds * 6.0f) > 0.0f ? 0.0f : 2.0f;
		glm::vec2 arrow_top(footer_x + footer_width + 10.0f, footer_y + 5.0f + bob_offset);
		for (int row_index = 0; row_index < 6; ++row_index) {
			float half_span = 6.0f - row_index;
			add_rectangle(arrow_top + glm::vec2(-half_span, row_index), glm::vec2(half_span * 2.0f, 1.0f), arrow_orange);
		}
	}
	submit_vertices(framebuffer_width, framebuffer_height);
}

void DialogueBubble::draw_name_card(const NameCardContent &content, int framebuffer_width, int framebuffer_height)
{
	if (content.appear_amount <= 0.0f) {
		return;
	}
	ui_vertices.clear();
	ui_pixel_size = std::max(1.0f, std::floor(framebuffer_height / 320.0f));
	glm::vec2 ui_canvas_size = glm::vec2(framebuffer_width, framebuffer_height) / ui_pixel_size;
	add_rectangle(glm::vec2(0.0f), ui_canvas_size, glm::vec4(0.05f, 0.03f, 0.08f, 0.35f * std::clamp(content.appear_amount, 0.0f, 1.0f)));

	const int card_width = 300;
	int card_height = controls_card_padding_top + controls_card_heading_height + 2 * controls_card_row_height + 8 + controls_card_footer_height;
	float pop_scale = ease_out_back(std::clamp(content.appear_amount, 0.0f, 1.0f));
	int shown_width = std::max(8, static_cast<int>(std::round(card_width * pop_scale)));
	int shown_height = std::max(4, static_cast<int>(std::round(card_height * pop_scale)));
	glm::vec2 card_centre = glm::floor(ui_canvas_size * 0.5f);
	float card_left = std::floor(card_centre.x - shown_width * 0.5f);
	float card_top = std::floor(card_centre.y - shown_height * 0.5f);
	add_pillow_rows(glm::vec2(card_left, card_top + 4.0f), glm::vec2(shown_width, shown_height), pop_scale, bubble_shadow);
	add_pillow_rows(glm::vec2(card_left, card_top), glm::vec2(shown_width, shown_height), pop_scale, bubble_cream);

	if (content.appear_amount >= 0.98f) {
		add_name_tag(content.title, glm::vec2(card_left + 22.0f, card_top - 11.0f), glm::vec4(0.55f, 0.62f, 0.85f, 1.0f));
		float content_left = card_left + controls_card_padding_x;
		float content_width = static_cast<float>(card_width - 2 * controls_card_padding_x);
		float heading_top = card_top + controls_card_padding_top;
		add_text(content.heading, static_cast<int>(content.heading.size()), glm::vec2(content_left, heading_top), heading_orange, 0.0f);
		add_rectangle(glm::vec2(content_left, heading_top + 15.0f), glm::vec2(std::floor(content_width * 0.31f), 1.0f), rule_tan);
		add_rectangle(glm::vec2(content_left + std::floor(content_width * 0.34f), heading_top + 15.0f), glm::vec2(std::floor(content_width * 0.45f), 1.0f), rule_tan);
		add_rectangle(glm::vec2(content_left + std::floor(content_width * 0.82f), heading_top + 15.0f), glm::vec2(std::floor(content_width * 0.18f), 1.0f), rule_tan);

		// Typed name with a blinking bar after it
		float input_y = heading_top + controls_card_heading_height;
		add_text(content.typed_name, static_cast<int>(content.typed_name.size()), glm::vec2(content_left, input_y), text_brown, 0.0f);
		if (std::fmod(content.time_seconds, 1.0f) < 0.6f) {
			add_rectangle(glm::vec2(content_left + measure_text_width(content.typed_name) + 2.0f, input_y + 3.0f), glm::vec2(2.0f, 10.0f), heading_orange);
		}
		// Line under typed name shows where letters go
		add_rectangle(glm::vec2(content_left, input_y + 16.0f), glm::vec2(content_width, 1.0f), rule_tan);
		add_text(content.hint_text, static_cast<int>(content.hint_text.size()), glm::vec2(content_left, input_y + 22.0f), rule_tan, 0.0f);

		float footer_y = card_top + card_height - controls_card_footer_height + 6.0f;
		int footer_width = measure_text_width(content.footer_text);
		float footer_x = std::floor(card_centre.x - footer_width * 0.5f);
		add_text(content.footer_text, static_cast<int>(content.footer_text.size()), glm::vec2(footer_x, footer_y), text_brown, 0.0f);
		float bob_offset = std::sin(content.time_seconds * 6.0f) > 0.0f ? 0.0f : 2.0f;
		glm::vec2 arrow_top(footer_x + footer_width + 10.0f, footer_y + 5.0f + bob_offset);
		for (int row_index = 0; row_index < 6; ++row_index) {
			float half_span = 6.0f - row_index;
			add_rectangle(arrow_top + glm::vec2(-half_span, row_index), glm::vec2(half_span * 2.0f, 1.0f), arrow_orange);
		}
	}
	submit_vertices(framebuffer_width, framebuffer_height);
}

void DialogueBubble::release()
{
	glDeleteBuffers(1, &vertex_buffer_id);
	glDeleteVertexArrays(1, &vertex_array_id);
	glDeleteProgram(program_id);
}
