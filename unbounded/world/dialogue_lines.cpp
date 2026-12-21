#include "dialogue_lines.h"

// Placeholder until character has a name
const char *player_speaker_name = "???";

// All spoken text lives here so lines can be rewritten without touching game logic
// Text avoids dashes and semicolons, pixel font has plain ASCII only
std::vector<WorldDialogue> build_dialogue_script()
{
	std::vector<WorldDialogue> script;

	WorldDialogue house_dialogue;
	house_dialogue.world_name = "house";
	house_dialogue.name_tag_colour = glm::vec3(0.78f, 0.36f, 0.4f);
	house_dialogue.arrival_lines = {
		"It's late. I left the PC on again.",
		"That door wasn't there this morning.",
		"(W, A, S and D to walk. Drag the mouse to look. E for the next line.)",
	};
	house_dialogue.repeat_arrival_lines = { "My room again. The PC's still on.", "I think that's the last door." };
	house_dialogue.idle_line_before_door = "I'm staying in for the rest of tonight.";
	house_dialogue.idle_line_with_door = "The door's by the desk. I could just walk through it.";
	// PC sits on desk in back left corner of room
	house_dialogue.landmark_lines = {
		{ glm::vec3(-1.32f, 0.0f, -1.25f), 0.75f, "Same old desktop. No new messages." },
		{ glm::vec3(0.0f, 0.0f, -1.45f), 0.6f, "There's a draught coming from this door." },
	};
	script.push_back(house_dialogue);

	WorldDialogue desert_dialogue;
	desert_dialogue.world_name = "desert";
	desert_dialogue.name_tag_colour = glm::vec3(0.84f, 0.48f, 0.3f);
	desert_dialogue.arrival_lines = {
		"Okay. Sand. And the door's sinking.",
		"So I can't go back that way.",
	};
	desert_dialogue.repeat_arrival_lines = { "Desert again, but the dunes are different." };
	desert_dialogue.after_walk_line = "At least my footprints show where I've been.";
	desert_dialogue.door_appears_line = "There's another door over there.";
	desert_dialogue.idle_line_before_door = "I can't see an end to this. Better keep walking.";
	desert_dialogue.idle_line_with_door = "I should walk into that door.";
	script.push_back(desert_dialogue);

	WorldDialogue snow_dialogue;
	snow_dialogue.world_name = "snow forest";
	snow_dialogue.name_tag_colour = glm::vec3(0.42f, 0.55f, 0.82f);
	snow_dialogue.arrival_lines = { "It's freezing. And really quiet." };
	snow_dialogue.repeat_arrival_lines = { "Snow again. Different trees." };
	snow_dialogue.after_walk_line = "My steps are really loud out here.";
	snow_dialogue.door_appears_line = "Door. Between the pines.";
	snow_dialogue.idle_line_before_door = "Too cold to stand around.";
	snow_dialogue.idle_line_with_door = "The door's over there. I'm not staying in this.";
	snow_dialogue.prop_lines = { { "gravestone", 2.2f, "A grave. The name's worn right off." } };
	script.push_back(snow_dialogue);

	WorldDialogue flower_dialogue;
	flower_dialogue.world_name = "flower field";
	flower_dialogue.name_tag_colour = glm::vec3(0.78f, 0.2f, 0.24f);
	flower_dialogue.arrival_lines = { "That's a lot of red flowers." };
	flower_dialogue.repeat_arrival_lines = { "The flower field again. Is the moon closer?" };
	flower_dialogue.after_walk_line = "I'm flattening every one I step on.";
	flower_dialogue.door_appears_line = "I can see a door out there.";
	flower_dialogue.idle_line_before_door = "I don't love it here. I should keep going.";
	flower_dialogue.idle_line_with_door = "Just head for the door.";
	script.push_back(flower_dialogue);

	WorldDialogue pool_dialogue;
	pool_dialogue.world_name = "pool rooms";
	pool_dialogue.name_tag_colour = glm::vec3(0.3f, 0.62f, 0.66f);
	pool_dialogue.arrival_lines = { "Why is it flooded? At least the water's warm." };
	pool_dialogue.repeat_arrival_lines = { "Pool rooms again." };
	pool_dialogue.after_walk_line = "My socks are never going to dry.";
	pool_dialogue.door_appears_line = "Door at the end of the hall.";
	pool_dialogue.idle_line_before_door = "This hall keeps going. So do I, I suppose.";
	pool_dialogue.idle_line_with_door = "The door's just up ahead. Walk into it.";
	script.push_back(pool_dialogue);

	WorldDialogue stair_dialogue;
	stair_dialogue.world_name = "stairwell";
	stair_dialogue.name_tag_colour = glm::vec3(0.55f, 0.5f, 0.42f);
	stair_dialogue.arrival_lines = { "Stairs going down. I can't see the bottom." };
	stair_dialogue.repeat_arrival_lines = { "Stairs again." };
	stair_dialogue.after_walk_line = "It really echoes in here.";
	stair_dialogue.door_appears_line = "A door. Maybe this one's the way out.";
	stair_dialogue.idle_line_before_door = "Nothing to do but keep going down.";
	stair_dialogue.idle_line_with_door = "The door's just a few steps down.";
	// Shut doors in wall belong to floors she passes, first one is close to arrival
	stair_dialogue.landmark_lines = { { glm::vec3(1.2f, 0.0f, 8.0f - 16.0f), 1.6f, "Locked. So was the last one." } };
	script.push_back(stair_dialogue);

	WorldDialogue sky_dialogue;
	sky_dialogue.world_name = "sky mirror";
	sky_dialogue.name_tag_colour = glm::vec3(0.36f, 0.56f, 0.9f);
	sky_dialogue.arrival_lines = {
		"The floor's just sky.",
		"...",
	};
	sky_dialogue.repeat_arrival_lines = { "Back on the water." };
	sky_dialogue.after_walk_line = "Okay, the ripples are nice.";
	sky_dialogue.after_walk_distance = 6.0f;
	sky_dialogue.door_appears_line = "There's a door out on the water.";
	sky_dialogue.idle_line_before_door = "Standing here won't get me anywhere.";
	sky_dialogue.idle_line_with_door = "Might as well see where that door goes.";
	script.push_back(sky_dialogue);

	return script;
}
