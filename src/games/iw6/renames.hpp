#pragma once

namespace zonetool::iw6::renames
{
	void load(const std::string& fastfile);
	void clear();
	bool any();
	std::string apply(std::int32_t type, const std::string& name);
}
