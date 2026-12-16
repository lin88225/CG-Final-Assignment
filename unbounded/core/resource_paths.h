#ifndef RESOURCE_PATHS_H
#define RESOURCE_PATHS_H

#include <string>
#include <fstream>

// Finds a file whether program runs from build folder or project root, like labs do with "../lab4/"
inline std::string resolve_resource_path(const std::string &relative_path)
{
	static const char *candidate_prefixes[] = { "../unbounded/", "unbounded/", "../../unbounded/", "./" };
	for (const char *prefix : candidate_prefixes) {
		std::string candidate_path = std::string(prefix) + relative_path;
		std::ifstream probe_stream(candidate_path);
		if (probe_stream.good()) {
			return candidate_path;
		}
	}
	return std::string("../unbounded/") + relative_path;
}

inline bool resource_exists(const std::string &relative_path)
{
	std::ifstream probe_stream(resolve_resource_path(relative_path));
	return probe_stream.good();
}

#endif
