#include <std_include.hpp>

#include "../include.hpp"
#include "colmap.hpp"
#include "havok.hpp"

namespace zonetool::iw8::converter::iw9::colmap
{
	void dump(clipMap_t* asset)
	{
		const auto data = havok::convert_tagfile(std::string_view(asset->havokWorldShapeData, asset->havokWorldShapeDataSize), asset->name);
		if (!data)
		{
			ZONETOOL_WARNING("col_map \"%s\" has no world collision", asset->name);
		}

		std::string havok_data(data.value_or(std::string{}));
		const auto name = map_name(asset->name);

		zonetool::iw9::MapEnts map_ents{};
		map_ents.name = zonetool::iw9::xhash_named(name);

		zonetool::iw9::clipMap_t converted{};
		converted.name = zonetool::iw9::xhash_named(name);
		converted.mapEnts = asset->mapEnts ? &map_ents : nullptr;
		std::memcpy(converted.broadphaseMin, asset->broadphaseMin, sizeof(vec3_t));
		std::memcpy(converted.broadphaseMax, asset->broadphaseMax, sizeof(vec3_t));
		converted.havokWorldShapeDataSize = static_cast<unsigned int>(havok_data.size());
		converted.havokWorldShapeData = havok_data.empty() ? nullptr : havok_data.data();
		converted.visionSetName = asset->visionSetName;
		converted.unknown2208 = asset->checksum; // TODO: checksum, not proven
		zonetool::iw9::clip_map::dump(&converted);

		add_csv_row("col_map", name);
	}
}
