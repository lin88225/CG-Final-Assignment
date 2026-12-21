#include "dialogue_director.h"

#include <algorithm>
#include <sstream>

namespace {

const float bubble_open_seconds = 0.22f;
const float bubble_close_seconds = 0.16f;
const float characters_per_second = 34.0f;
const float sentence_end_pause_seconds = 0.3f;
const float comma_pause_seconds = 0.12f;
const float idle_seconds_before_hint = 11.0f;

}

std::string DialogueDirector::wrap_to_bubble(const std::string &line_text)
{
	std::istringstream word_stream(line_text);
	std::string next_word;
	std::string wrapped_text;
	std::string current_row;
	int width_limit = DialogueBubble::line_width_limit();
	while (word_stream >> next_word) {
		std::string candidate_row = current_row.empty() ? next_word : current_row + " " + next_word;
		if (!current_row.empty() && DialogueBubble::measure_text_width(candidate_row) > width_limit) {
			wrapped_text += current_row + "\n";
			current_row = next_word;
		} else {
			current_row = candidate_row;
		}
	}
	return wrapped_text + current_row;
}

void DialogueDirector::say(const std::string &line_text)
{
	if (!line_text.empty()) {
		queued_lines.push_back(wrap_to_bubble(line_text));
	}
}

void DialogueDirector::on_enter_world(const std::string &world_name, bool is_repeat_visit)
{
	queued_lines.clear();
	current_line_phase = LinePhase::empty;
	active_script_index = -1;
	for (size_t script_index = 0; script_index < world_scripts.size(); ++script_index) {
		if (world_scripts[script_index].world_name == world_name) active_script_index = static_cast<int>(script_index);
	}
	const WorldDialogue *active_script = this->active_script();
	walk_line_said = false;
	door_line_said = false;
	seconds_standing_still = 0.0f;
	idle_line_before_door_said = false;
	idle_line_with_door_said = false;
	// Spot hints are for first visit only
	landmark_line_said.assign(active_script ? active_script->landmark_lines.size() : 0, is_repeat_visit);
	prop_line_said.assign(active_script ? active_script->prop_lines.size() : 0, is_repeat_visit);
	if (!active_script) return;
	const std::vector<std::string> &arrival_lines = is_repeat_visit && !active_script->repeat_arrival_lines.empty()
		? active_script->repeat_arrival_lines : active_script->arrival_lines;
	for (const std::string &arrival_line : arrival_lines) say(arrival_line);
}

void DialogueDirector::start_next_line()
{
	if (queued_lines.empty()) {
		current_line_phase = LinePhase::empty;
		return;
	}
	current_line_text = queued_lines.front();
	queued_lines.pop_front();
	current_line_phase = LinePhase::opening;
	phase_timer = 0.0f;
	typed_character_progress = 0.0f;
	punctuation_pause_left = 0.0f;
	last_typed_character_count = 0;
}

void DialogueDirector::advance()
{
	if (current_line_phase == LinePhase::typing || current_line_phase == LinePhase::opening) {
		finish_current_line();
	} else if (current_line_phase == LinePhase::waiting) {
		current_line_phase = LinePhase::closing;
		phase_timer = 0.0f;
	}
}

void DialogueDirector::finish_current_line()
{
	if (current_line_phase == LinePhase::empty) start_next_line();
	if (current_line_phase == LinePhase::empty) return;
	typed_character_progress = static_cast<float>(current_line_text.size());
	current_line_phase = LinePhase::waiting;
	phase_timer = 0.0f;
}

void DialogueDirector::update(float delta_seconds, const DialogueSituation &situation)
{
	if (situation.transition_running) return;
	const WorldDialogue *active_script = this->active_script();

	// Hint triggers, checked before typing so a new line can start this frame
	if (active_script) {
		seconds_standing_still = situation.player_is_moving ? 0.0f : seconds_standing_still + delta_seconds;
		bool bubble_is_free = current_line_phase == LinePhase::empty && queued_lines.empty();

		for (size_t landmark_index = 0; landmark_index < active_script->landmark_lines.size(); ++landmark_index) {
			const LandmarkLine &landmark = active_script->landmark_lines[landmark_index];
			glm::vec3 offset = situation.player_position - landmark.position;
			offset.y = 0.0f;
			if (!landmark_line_said[landmark_index] && glm::length(offset) < landmark.trigger_radius && bubble_is_free) {
				landmark_line_said[landmark_index] = true;
				say(landmark.text);
				bubble_is_free = false;
			}
		}
		for (size_t prop_line_index = 0; prop_line_index < active_script->prop_lines.size(); ++prop_line_index) {
			const PropLine &prop_line = active_script->prop_lines[prop_line_index];
			if (prop_line_said[prop_line_index] || !bubble_is_free || !situation.is_near_prop) continue;
			if (situation.is_near_prop(prop_line.prop_name, prop_line.trigger_radius)) {
				prop_line_said[prop_line_index] = true;
				say(prop_line.text);
				bubble_is_free = false;
			}
		}
		if (situation.exit_door_rising && !door_line_said) {
			door_line_said = true;
			say(active_script->door_appears_line);
		}
		if (!walk_line_said && situation.walked_distance >= active_script->after_walk_distance && bubble_is_free) {
			walk_line_said = true;
			say(active_script->after_walk_line);
			bubble_is_free = false;
		}
		// Each idle line is said once, standing still again stays quiet
		bool &idle_line_said = situation.exit_door_visible ? idle_line_with_door_said : idle_line_before_door_said;
		if (seconds_standing_still > idle_seconds_before_hint && !idle_line_said && bubble_is_free) {
			idle_line_said = true;
			say(situation.exit_door_visible ? active_script->idle_line_with_door : active_script->idle_line_before_door);
		}
	}

	phase_timer += delta_seconds;
	switch (current_line_phase) {
	case LinePhase::empty:
		start_next_line();
		break;
	case LinePhase::opening:
		if (phase_timer >= bubble_open_seconds) {
			current_line_phase = LinePhase::typing;
			phase_timer = 0.0f;
		}
		break;
	case LinePhase::typing: {
		if (punctuation_pause_left > 0.0f) {
			punctuation_pause_left -= delta_seconds;
			break;
		}
		typed_character_progress += delta_seconds * characters_per_second;
		int typed_character_count = std::min(static_cast<int>(typed_character_progress), static_cast<int>(current_line_text.size()));
		// Short stop after sentence ends and commas, like someone talking
		for (int character_index = last_typed_character_count; character_index < typed_character_count; ++character_index) {
			char typed_character = current_line_text[character_index];
			bool next_is_space = character_index + 1 >= static_cast<int>(current_line_text.size()) || current_line_text[character_index + 1] == ' ' || current_line_text[character_index + 1] == '\n';
			if ((typed_character == '.' || typed_character == '!' || typed_character == '?') && next_is_space) {
				punctuation_pause_left = sentence_end_pause_seconds;
				typed_character_count = character_index + 1;
				typed_character_progress = static_cast<float>(typed_character_count);
				break;
			}
			if (typed_character == ',') {
				punctuation_pause_left = comma_pause_seconds;
				typed_character_count = character_index + 1;
				typed_character_progress = static_cast<float>(typed_character_count);
				break;
			}
		}
		last_typed_character_count = typed_character_count;
		if (typed_character_count >= static_cast<int>(current_line_text.size())) {
			current_line_phase = LinePhase::waiting;
			phase_timer = 0.0f;
		}
		break;
	}
	case LinePhase::waiting: {
		// Long lines stay up longer so they can be read
		float reading_seconds = 2.4f + 0.035f * current_line_text.size();
		if (phase_timer >= reading_seconds) {
			current_line_phase = LinePhase::closing;
			phase_timer = 0.0f;
		}
		break;
	}
	case LinePhase::closing:
		if (phase_timer >= bubble_close_seconds) {
			start_next_line();
		}
		break;
	}
}

DialogueBubbleContent DialogueDirector::bubble_content(float time_seconds) const
{
	DialogueBubbleContent content;
	content.time_seconds = time_seconds;
	if (current_line_phase == LinePhase::empty) return content;
	content.speaker_name = player_speaker_name;
	content.full_text = current_line_text;
	content.visible_character_count = static_cast<int>(typed_character_progress);
	content.show_continue_arrow = current_line_phase == LinePhase::waiting;
	if (const WorldDialogue *active_script = this->active_script()) content.name_tag_colour = active_script->name_tag_colour;
	switch (current_line_phase) {
	case LinePhase::opening: content.appear_amount = std::min(1.0f, phase_timer / bubble_open_seconds); break;
	case LinePhase::closing: content.appear_amount = std::max(0.0f, 1.0f - phase_timer / bubble_close_seconds); break;
	default: content.appear_amount = 1.0f; break;
	}
	return content;
}
