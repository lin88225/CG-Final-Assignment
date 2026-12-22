#ifndef PLAYER_NAME_H
#define PLAYER_NAME_H

#include <string>

// Most letters a name may hold, so it fits the name tag
const size_t player_name_letter_limit = 12;

// Adds one typed character, only plain ASCII the pixel font can draw, and never a space first
inline std::string add_name_character(const std::string &current_name, unsigned int code_point)
{
	bool drawable = code_point >= 32 && code_point <= 126;
	bool is_first_space = code_point == 32 && current_name.empty();
	if (!drawable || is_first_space || current_name.size() >= player_name_letter_limit) return current_name;
	return current_name + static_cast<char>(code_point);
}

inline std::string remove_name_character(const std::string &current_name)
{
	return current_name.empty() ? current_name : current_name.substr(0, current_name.size() - 1);
}

// Name the character gets once player presses enter, empty or blank keeps fallback
inline std::string finished_name(const std::string &typed_name, const std::string &fallback_name)
{
	size_t last_letter = typed_name.find_last_not_of(' ');
	return last_letter == std::string::npos ? fallback_name : typed_name.substr(0, last_letter + 1);
}

#endif
