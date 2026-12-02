#include <std_include.hpp>

#include "../include.hpp"
#include "comworld.hpp"

namespace zonetool::iw9::converter::jup::comworld
{
	namespace
	{
		namespace target = zonetool::jup;

		target::ComPrimaryLight* convert_lights(const ComPrimaryLight* lights, const unsigned int count, utils::memory::allocator& allocator)
		{
			if (!lights || !count)
			{
				return nullptr;
			}

			static_assert(offsetof(target::ComPrimaryLight, unknown8) == offsetof(ComPrimaryLight, unknown8));
			static_assert(offsetof(target::ComPrimaryLight, lightStateIndex) - offsetof(target::ComPrimaryLight, intensity)
				== offsetof(ComPrimaryLight, rotationLimit) - offsetof(ComPrimaryLight, intensity));

			const auto result = allocator.allocate_array<target::ComPrimaryLight>(count);
			for (auto i = 0u; i < count; i++)
			{
				const auto& src = lights[i];
				auto& dst = result[i];
				std::memcpy(&dst, &src, offsetof(ComPrimaryLight, intensity));
				std::memcpy(&dst.intensity, &src.intensity, offsetof(ComPrimaryLight, rotationLimit) - offsetof(ComPrimaryLight, intensity));
				dst.lightStateIndex = 0xFFFF;
				dst.filterStateIndex = src.filterStateIndex;
				dst.filterStateValue = src.filterStateValue;
				dst.rotationLimit = src.rotationLimit;
				dst.translationLimit = src.translationLimit;
				dst.def = reinterpret_cast<target::GfxLightDef*>(src.def);
			}
			return result;
		}

		target::ComWorld* convert(ComWorld* asset, utils::memory::allocator& allocator)
		{
			static_assert(offsetof(target::ComWorld, unknown168) == offsetof(ComWorld, numUmbraGates));

			const auto result = allocator.allocate<target::ComWorld>();
			std::memcpy(result, asset, offsetof(ComWorld, numUmbraGates));
			result->primaryLights = convert_lights(asset->primaryLights, asset->primaryLightCount, allocator);
			result->unknownF0 = convert_lights(asset->unknownF0, asset->primaryLightCount, allocator);
			result->numUmbraGates = asset->numUmbraGates;
			result->unknown1A4 = asset->unknown16C;
			result->umbraGateNames = asset->umbraGateNames;
			std::memcpy(result->umbraGateInitialStates, asset->umbraGateInitialStates, sizeof(result->umbraGateInitialStates));
			return result;
		}
	}

	void dump(ComWorld* asset)
	{
		utils::memory::allocator allocator;
		const auto converted = convert(asset, allocator);
		target::com_world::dump(converted);
		add_csv_row(target::type_to_string(target::ASSET_TYPE_COMWORLD), target::get_asset_name(target::ASSET_TYPE_COMWORLD, converted));
	}
}
