#pragma once

#include <iw8/iw8.hpp>

namespace zonetool::iw8::converter::backport
{
	void add_csv_row(std::string_view type, std::string_view name);
	const std::filesystem::path& target_folder();
}
