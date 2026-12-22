#ifndef DIALOGUE_DIRECTOR_H
#define DIALOGUE_DIRECTOR_H

#include <render/dialogue_bubble.h>
#include <world/dialogue_lines.h>

#include <deque>
#include <functional>
#include <string>
#include <vector>

// What director needs to know about game each frame to pick a hint
struct DialogueSituation {
	glm::vec3 player_position = glm::vec3(0.0f);
	bool player_is_moving = false;
	bool exit_door_visible = false;
	bool exit_door_rising = false;
	float walked_distance = 0.0f;
	bool transition_running = false;
	// Asks whether a prop of this name stands within a distance of her, left empty when worlds have no props
	std::function<bool(const std::string &, float)> is_near_prop;
};

// Decides when character speaks and types each line out letter by letter
class DialogueDirector {
public:
	void set_script(std::vector<WorldDialogue> script_for_every_world) { world_scripts = std::move(script_for_every_world); active_script_index = -1; }
	void on_enter_world(const std::string &world_name, bool is_repeat_visit);
	void update(float delta_seconds, const DialogueSituation &situation);
	// Skip key: finishes typing, or moves to next line when typing is done
	void advance();
	// Shows whole current line at once, used by capture mode
	void finish_current_line();
	DialogueBubbleContent bubble_content(float time_seconds) const;
	// Name on tag of every bubble, starts as player_speaker_name
	void set_speaker_name(const std::string &new_speaker_name) { speaker_name = new_speaker_name; }
	bool is_showing_line() const { return current_line_phase != LinePhase::empty; }

	// Puts a line in queue, wrapped to fit bubble
	void say(const std::string &line_text);

private:
	std::string speaker_name = player_speaker_name;
	enum class LinePhase { empty, opening, typing, waiting, closing };
	void start_next_line();
	static std::string wrap_to_bubble(const std::string &line_text);

	std::vector<WorldDialogue> world_scripts;
	// Index into world_scripts, minus one when world has no lines. An index stays valid if script is replaced
	int active_script_index = -1;
	const WorldDialogue *active_script() const { return active_script_index >= 0 && active_script_index < static_cast<int>(world_scripts.size()) ? &world_scripts[active_script_index] : nullptr; }
	std::deque<std::string> queued_lines;

	LinePhase current_line_phase = LinePhase::empty;
	std::string current_line_text;
	float phase_timer = 0.0f;
	float typed_character_progress = 0.0f;
	float punctuation_pause_left = 0.0f;
	int last_typed_character_count = 0;

	// Per world visit flags so every popup fires once
	std::vector<bool> landmark_line_said;
	std::vector<bool> prop_line_said;
	bool idle_line_before_door_said = false;
	bool idle_line_with_door_said = false;
	bool walk_line_said = false;
	bool door_line_said = false;
	float seconds_standing_still = 0.0f;
};

#endif
