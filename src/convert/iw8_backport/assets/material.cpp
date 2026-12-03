#include <std_include.hpp>
#include "../include.hpp"
#include "material.hpp"
#include "techset.hpp"

namespace zonetool::iw8::converter::backport::material
{
	void dump(Material* asset)
	{
		if (!asset->techniqueSet)
		{
			zonetool::iw8::material::dump(asset);
			return;
		}

		const auto mapping = techset::map(asset);
		if (!mapping)
		{
			ZONETOOL_WARNING("Material \"%s\" keeps techset \"%s\", IW8 1.20 has no techset for it", asset->name, asset->techniqueSet->name);
			zonetool::iw8::material::dump(asset);
			return;
		}

		auto converted = *asset;
		auto techset = *asset->techniqueSet;
		techset.name = mapping->name.data();
		converted.techniqueSet = &techset;

		const auto closest = mapping->kind == techset::match::closest;
		if (closest)
		{
			ZONETOOL_WARNING("Material \"%s\": techset \"%s\" has no IW8 1.20 build, it uses \"%s\"", asset->name, asset->techniqueSet->name, techset.name); // TODO: closest 1.20 techset, convert natively

			if (converted.constantCount)
			{
				converted.constantBufferCount = 0;
				converted.constantBufferIndex = nullptr;
				converted.constantBufferTable = nullptr;
			}
		}

		techset::use(mapping->name, closest && converted.constantCount);
		zonetool::iw8::material::dump(&converted);
	}
}
