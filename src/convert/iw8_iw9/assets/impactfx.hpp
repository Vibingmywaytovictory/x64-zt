#pragma once

namespace zonetool::iw8::converter::iw9::impactfx
{
	struct impact_type
	{
		const char* name;
		bool registered;
		std::optional<unsigned int> source;
	};

	void dump(FxImpactTable* asset);
}
