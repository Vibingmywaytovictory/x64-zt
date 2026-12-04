#include <std_include.hpp>
#include "../include.hpp"
#include "material.hpp"
#include "gfximage.hpp"
#include "techset.hpp"

#include <list>

namespace zonetool::iw8::converter::backport::material
{
	namespace
	{
		constexpr auto ocean_water_techset = "tw/lit_3_lit_bad_ta1_81006_1002000000010002_0_1_1_0_0_193810015b_0_0_1_0_0";
		constexpr auto ocean_water_color_img = "cp_rave_water_lake_01_c&defaultspec~3601129516368716619";
		constexpr auto ocean_water_normal_img = "cp_rave_water_lake_01_n&white~9191466797735456734";

		std::unordered_set<std::string> pending_target_images;

		bool has_texture_index(const Material* asset, const unsigned char index)
		{
			for (auto i = 0; asset->textureTable && i < asset->textureCount; ++i)
			{
				if (asset->textureTable[i].index == index)
				{
					return true;
				}
			}
			return false;
		}

		const char* default_image_for_slot(const std::uint16_t index)
		{
			if (index == MATERIAL_TEXTURE_LAYER_NORMAL)
			{
				return "$identitynormalmap";
			}
			if (index == MATERIAL_TEXTURE_LAYER_MASK || index == MATERIAL_TEXTURE_LAYER_ALPHA || index == 145)
			{
				return "$white";
			}
			return "$black";
		}

		void set_constant(std::vector<MaterialConstantDef>& constants, const unsigned char index, const std::array<float, 4>& literal)
		{
			for (auto& c : constants)
			{
				if (c.index == index)
				{
					std::memcpy(c.literal, literal.data(), sizeof(c.literal));
					return;
				}
			}
			MaterialConstantDef entry{};
			entry.index = index;
			std::memcpy(entry.literal, literal.data(), sizeof(entry.literal));
			constants.emplace_back(entry);
		}

		bool try_dump_ocean_atlas(Material* asset)
		{
			const std::string_view ts_name = asset->techniqueSet->name ? asset->techniqueSet->name : "";
			if (!ts_name.starts_with("tw/lit_3_lit_bad_ta1_") || !has_texture_index(asset, 138) || !has_texture_index(asset, 140))
			{
				return false;
			}

			if (techset::required_textures(ocean_water_techset).empty())
			{
				return false;
			}

			auto converted = *asset;
			converted.flags = 0x1e03;
			auto techset = *asset->techniqueSet;
			techset.name = ocean_water_techset;
			converted.techniqueSet = &techset;

			GfxImage color_img{};
			color_img.name = ocean_water_color_img;
			GfxImage normal_img{};
			normal_img.name = ocean_water_normal_img;
			GfxImage white_img{};
			white_img.name = "$white";
			GfxImage black_img{};
			black_img.name = "$black";

			std::array<MaterialTextureDef, 4> textures
			{
				MaterialTextureDef{0, &color_img},
				MaterialTextureDef{9, &normal_img},
				MaterialTextureDef{27, &white_img},
				MaterialTextureDef{59, &black_img},
			};
			converted.textureCount = static_cast<unsigned char>(textures.size());
			converted.textureTable = textures.data();

			std::vector<MaterialConstantDef> constants;
			for (auto i = 0; asset->constantTable && i < asset->constantCount; ++i)
			{
				const auto idx = asset->constantTable[i].index;
				if (idx == 0 || idx == 9 || idx == 72)
				{
					auto entry = asset->constantTable[i];
					if (idx == 0)
					{
						MaterialLayerFlagsConstant flags{};
						std::memcpy(&flags, entry.literal, sizeof(flags));
						flags.uvScale[0] = 0x6100;
						flags.uvScale[1] = 0x6100;
						std::memcpy(entry.literal, &flags, sizeof(flags));
					}
					constants.emplace_back(entry);
				}
			}
			constexpr std::array<std::uint32_t, 4> water_ranges_raw{0x9u, 0x6300ffu, 0x4f800000u, 0x0u};
			std::array<float, 4> water_ranges{};
			std::memcpy(water_ranges.data(), water_ranges_raw.data(), sizeof(water_ranges));
			set_constant(constants, 54, water_ranges);
			set_constant(constants, 63, {0.0f, 0.0f, 0.0f, 0.0f});
			set_constant(constants, 87, {1e14f, 1e-10f, 0.0f, 1.0f});
			set_constant(constants, 88, {1.0f, 1.0f, 1.0f, 1.0f});
			set_constant(constants, 89, {0.21404f, 0.21404f, 0.21404f, 0.5f});
			set_constant(constants, 110, {0.75f, 0.6f, 0.0f, -0.006f});
			set_constant(constants, 111, {0.5f, 0.7f, 0.0f, -0.014f});
			std::ranges::sort(constants, {}, &MaterialConstantDef::index);
			converted.constantCount = static_cast<unsigned char>(constants.size());
			converted.constantTable = constants.data();

			converted.constantBufferCount = 0;
			converted.constantBufferIndex = nullptr;
			converted.constantBufferTable = nullptr;

			pending_target_images.insert(ocean_water_color_img);
			pending_target_images.insert(ocean_water_normal_img);
			add_csv_row("image", ocean_water_color_img);
			add_csv_row("image", ocean_water_normal_img);
			add_csv_row("image", ",$white");
			add_csv_row("image", ",$black");

			techset::use(ocean_water_techset, true);
			ZONETOOL_INFO("Material \"%s\": converted 1.67 ocean atlas to IW8 1.20 scrolling water \"%s\"", asset->name, ocean_water_techset);
			zonetool::iw8::material::dump(&converted);
			return true;
		}
	}

	void dump(Material* asset)
	{
		if (!asset->techniqueSet)
		{
			zonetool::iw8::material::dump(asset);
			return;
		}

		if (try_dump_ocean_atlas(asset))
		{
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

		std::vector<MaterialTextureDef> textures;
		if (converted.textureTable && converted.textureCount)
		{
			textures.assign(converted.textureTable, converted.textureTable + converted.textureCount);
		}
		std::list<GfxImage> synth_images;
		auto added_textures = false;
		for (const auto req_idx : techset::required_textures(mapping->name))
		{
			const auto found = std::ranges::any_of(textures, [req_idx](const MaterialTextureDef& def)
			{
				return def.index == req_idx;
			});
			if (!found)
			{
				auto& img = synth_images.emplace_back();
				img.name = default_image_for_slot(req_idx);
				textures.emplace_back(MaterialTextureDef{static_cast<unsigned char>(req_idx), &img});
				add_csv_row("image", ","s + img.name);
				added_textures = true;
				ZONETOOL_INFO("Material \"%s\": added \"%s\" for missing texture slot %u", asset->name, img.name, req_idx);
			}
		}
		if (added_textures)
		{
			std::ranges::sort(textures, {}, &MaterialTextureDef::index);
			converted.textureCount = static_cast<unsigned char>(textures.size());
			converted.textureTable = textures.data();
		}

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

	void dump_pending()
	{
		if (pending_target_images.empty())
		{
			return;
		}

		auto previous_files = game_files::exchange(open_target_files());
		const auto _ = gsl::finally([&previous_files] { game_files::set(std::move(previous_files)); });

		for (const auto& zone_name : {"mp_donetsk"s, "mp_br_quarry"s})
		{
			if (pending_target_images.empty())
			{
				break;
			}

			for_each_zone_asset(zone_name, ASSET_TYPE_IMAGE, [](void* header)
			{
				auto* image = static_cast<GfxImage*>(header);
				if (image && image->name && pending_target_images.erase(image->name))
				{
					gfximage::dump(image);
				}
			});
		}

		for (const auto& missing : pending_target_images)
		{
			ZONETOOL_WARNING("IW8 1.20 water image \"%s\" was not found", missing.data());
		}
		pending_target_images.clear();
	}
}
