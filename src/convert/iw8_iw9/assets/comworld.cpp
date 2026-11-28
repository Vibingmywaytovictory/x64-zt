#include <std_include.hpp>

#include "../include.hpp"
#include "comworld.hpp"

namespace zonetool::iw8::converter::iw9::comworld
{
	namespace
	{
		namespace target = zonetool::iw9;

		unsigned int last_sun_light(const ComWorld* asset, const GfxWorld* world)
		{
			if (world)
			{
				return world->lastSunPrimaryLightIndex;
			}

			auto last_sun = 0u;
			while (last_sun + 1 < asset->primaryLightCount && asset->primaryLights[last_sun + 1].type == GFX_LIGHT_TYPE_DIR)
			{
				last_sun++;
			}

			ZONETOOL_WARNING("comworld \"%s\": no gfxworld is loaded, the last sun light %u comes from the light types", asset->name, last_sun);
			return last_sun;
		}

		std::vector<unsigned int> resident_lights(const ComWorld* asset, const unsigned int last_sun)
		{
			std::vector<unsigned int> lights;
			for (auto i = 0u; i <= last_sun && i < asset->primaryLightCount; i++)
			{
				lights.emplace_back(i);
			}

			for (auto i = 0u; i < asset->scriptablePrimaryLightCount; i++)
			{
				const auto index = asset->firstScriptablePrimaryLight + i;
				if (index > last_sun && index < asset->primaryLightCount)
				{
					lights.emplace_back(index);
				}
			}

			return lights;
		}

		void convert_light(const ComPrimaryLight& source, target::ComPrimaryLight& light, unsigned int& lost_defs)
		{
			light.type = source.type;
			light.canUseShadowMap = source.canUseShadowMap;
			light.needsDynamicShadows = source.needsDynamicShadows;
			light.isVolumetric = source.isVolumetric;
			light.unknown7 = 1;
			light.intensity = source.intensity;
			std::memcpy(light.colorLinearSrgb, source.colorLinearSrgb, sizeof(vec3_t));
			std::memcpy(light.dir, source.dir, sizeof(vec3_t));
			std::memcpy(light.up, source.up, sizeof(vec3_t));
			std::memcpy(light.origin, source.origin, sizeof(vec3_t));
			light.radius = source.radius;
			light.unknown4C[0] = 0.0f;
			light.unknown4C[1] = 1.0f;
			light.bulbRadius = source.bulbRadius;
			std::memcpy(light.bulbLength, source.bulbLength, sizeof(vec3_t));
			light.cosHalfFovOuter = source.cosHalfFovOuter;
			light.cosHalfFovInner = source.cosHalfFovInner;
			light.shadowNearPlaneBias = source.shadowNearPlaneBias;
			light.cosHalfFovCollimation = source.cosHalfFovCollimation;
			light.rotationLimit = source.rotationLimit;
			light.translationLimit = source.translationLimit;
			if (source.defName && *source.defName)
			{
				lost_defs++;
			}
		}

		void convert_light_frustums(const GfxWorld* world, const std::vector<unsigned int>& lights, target::ComWorld& converted,
			utils::memory::allocator& allocator)
		{
			static_assert(sizeof(target::ComEntry10) == sizeof(vec4_t));
			static_assert(sizeof(target::ComEntryC) == sizeof(vec3_t));

			converted.unknown78 = allocator.allocate_array<target::ComPrimaryLightUnknown20>(lights.size());
			if (!world || !world->lightViewFrustums)
			{
				return;
			}

			for (auto i = 0u; i < lights.size(); i++)
			{
				if (lights[i] >= world->primaryLightCount)
				{
					continue;
				}

				const auto& frustum = world->lightViewFrustums[lights[i]];
				auto& result = converted.unknown78[i];
				result.unknown8Count = frustum.planeCount;
				result.unknown10Count = frustum.indexCount;
				result.unknown18Count = frustum.vertexCount;
				result.unknown8 = reinterpret_cast<target::ComEntry10*>(frustum.planes);
				result.unknown10 = frustum.indices;
				result.unknown18 = reinterpret_cast<target::ComEntryC*>(frustum.vertices);
			}
		}

		void convert_light_meshes(const std::size_t count, target::ComWorldUnknown70& meshes, utils::memory::allocator& allocator)
		{
			meshes.count = static_cast<unsigned int>(count);
			meshes.unknown10 = allocator.allocate_array<unsigned int>(count);
			meshes.unknown18 = allocator.allocate_array<unsigned int>(count);
			meshes.unknown20 = allocator.allocate_array<unsigned short>(count);
			meshes.unknown28 = allocator.allocate_array<unsigned short>(count);
			meshes.unknown30 = allocator.allocate_array<target::ComEntry18>(count);
			meshes.unknown38 = allocator.allocate_array<unsigned int>(count);
			meshes.unknown40 = allocator.allocate_array<unsigned int>(count);
			meshes.unknown48 = allocator.allocate_array<unsigned short>(count);
			meshes.unknown50 = allocator.allocate_array<unsigned short>(count);
			meshes.unknown58 = allocator.allocate_array<target::ComEntry18>(count);

			const float empty_bounds[6]{0.0f, 0.0f, 0.0f, -FLT_MAX, -FLT_MAX, -FLT_MAX};
			for (auto i = 0u; i < count; i++)
			{
				std::memcpy(&meshes.unknown30[i], empty_bounds, sizeof(empty_bounds));
				std::memcpy(&meshes.unknown58[i], empty_bounds, sizeof(empty_bounds));
			}
		}

		void convert_umbra_gates(const ComWorld* asset, target::ComWorld& converted, utils::memory::allocator& allocator)
		{
			static_assert(sizeof(converted.umbraGateInitialStates) == sizeof(asset->umbraGateInitialStates));

			converted.numUmbraGates = asset->numUmbraGates;
			converted.umbraGateNames = asset->numUmbraGates ? allocator.allocate_array<const char*>(asset->numUmbraGates) : nullptr;
			for (auto i = 0u; i < asset->numUmbraGates; i++)
			{
				converted.umbraGateNames[i] = asset->umbraGateNames[i];
			}

			std::memcpy(converted.umbraGateInitialStates, asset->umbraGateInitialStates, sizeof(converted.umbraGateInitialStates));
		}
	}

	zonetool::iw9::ComWorld* convert(ComWorld* asset, utils::memory::allocator& allocator)
	{
		static_assert(sizeof(target::ComWorld::unknown8) == offsetof(ComWorld, primaryLightCount) - offsetof(ComWorld, isInUse));

		const auto* world = static_cast<GfxWorld*>(db_find_asset(ASSET_TYPE_GFXWORLD, asset->name));
		const auto last_sun = last_sun_light(asset, world);
		const auto lights = resident_lights(asset, last_sun);

		const auto converted = allocator.allocate<target::ComWorld>();
		converted->name = target::xhash_named(map_name(asset->name));
		std::memcpy(converted->unknown8, &asset->isInUse, sizeof(converted->unknown8));

		converted->unknown68BitCount = asset->primaryLightCount;
		converted->primaryLightCount = static_cast<unsigned int>(lights.size());
		converted->primaryLights = allocator.allocate_array<target::ComPrimaryLight>(lights.size());
		converted->unknownF0 = allocator.allocate_array<target::ComPrimaryLight>(lights.size());
		converted->unknownF8 = allocator.allocate_array<unsigned short>(lights.size());

		auto lost_defs = 0u;
		for (auto i = 0u; i < lights.size(); i++)
		{
			convert_light(asset->primaryLights[lights[i]], converted->primaryLights[i], lost_defs);
			converted->unknownF0[i] = converted->primaryLights[i];
			converted->unknownF8[i] = static_cast<unsigned short>(lights[i]);
		}

		convert_light_frustums(world, lights, *converted, allocator);
		convert_light_meshes(lights.size(), converted->unknown80, allocator);

		converted->scriptablePrimaryLightCount = asset->scriptablePrimaryLightCount;
		converted->firstScriptablePrimaryLight = asset->firstScriptablePrimaryLight;
		converted->firstScriptableResidentLight = asset->scriptablePrimaryLightCount ? last_sun + 1 : 0xFFFFFFFF;
		converted->unknown110 = allocator.allocate_array<unsigned int>((asset->primaryLightCount + 31) >> 5);

		converted->transientTableSize = asset->transientTableSize;
		converted->transientTable = asset->transientTable;
		converted->changeListInfo.changeListNumber = asset->changeListInfo.changeListNumber;
		converted->changeListInfo.time = asset->changeListInfo.time;
		converted->changeListInfo.userName = asset->changeListInfo.userName;
		convert_umbra_gates(asset, *converted, allocator);

		const auto dropped = asset->primaryLightCount - static_cast<unsigned int>(lights.size());
		if (dropped)
		{
			ZONETOOL_WARNING("comworld \"%s\": %u of %u static primary lights are dropped, the light stream assets are not written", asset->name,
				dropped, asset->primaryLightCount);
		}

		if (lost_defs)
		{
			ZONETOOL_WARNING("comworld \"%s\": %u resident light defs are dropped, there is no light def converter", asset->name, lost_defs);
		}

		ZONETOOL_WARNING("comworld \"%s\": the light volume meshes and the light stream assets are written empty", asset->name);
		return converted;
	}

	void dump(ComWorld* asset)
	{
		utils::memory::allocator allocator;
		const auto converted = convert(asset, allocator);
		zonetool::iw9::com_world::dump(converted);
		add_csv_row("com_map", map_name(asset->name));
	}
}
