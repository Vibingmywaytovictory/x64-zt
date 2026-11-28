#include <std_include.hpp>

#include "../include.hpp"
#include "material.hpp"

#include "gfximage.hpp"

#include <iw9/zone/loader.hpp>

#include <game.hpp>
#include <io/game_files.hpp>

#include <bit>

namespace zonetool::iw9
{
	const game& definition();
}

namespace zonetool::iw8::converter::iw9::material
{
	namespace
	{
		namespace target = zonetool::iw9;

		// TODO: replace the stock IW9 techsets with a native techset port
		const char* const stock_material_zone = "mp_fort";
		const char* const stock_techset_zone = "techsets_mp_fort";
		const char* const common_techset_zones[] = {"techsets_global", "techsets_global_shared_mp", "techsets_global_stream_mp", "techsets_ingame",
			"techsets_ingame_base_mp", "techsets_ingame_mp", "techsets_ingame_shared_mp"};

		const std::uint64_t identity_normal_image = 0x5C2D1C3E952CB190;

		std::unordered_set<std::uint64_t> donor_techsets;
		std::unordered_set<std::uint64_t> common_techsets;
		std::unordered_set<std::string> dumped_materials;

		std::uint64_t hash_value(const target::XHash hash)
		{
			return hash.value & 0x7FFFFFFFFFFFFFFF;
		}

		std::uint64_t builtin_image(const std::string_view name)
		{
			return target::xhash(name).value;
		}

		int popcount_layers(const unsigned char mask)
		{
			return std::popcount(static_cast<unsigned int>(mask & 0xF));
		}

		bool is_unused_layer_image(const std::uint64_t image)
		{
			return image == builtin_image("$white");
		}

		std::unordered_set<std::uint64_t> inline_hashes(const target::loaded_zone& zone, const target::XAssetType type)
		{
			std::unordered_set<std::uint64_t> hashes;
			for (const auto& asset : zone.assets)
			{
				if (!asset.referenced && asset.type == type)
				{
					hashes.emplace(hash_value(*target::get_asset_loader(type).hash(asset.header)));
				}
			}

			return hashes;
		}

		std::unique_ptr<target::loaded_zone> load_iw9_zone(const char* zone_name)
		{
			const auto path = game_files::find_zone(zone_name);
			if (!path)
			{
				ZONETOOL_WARNING("IW9 zone \"%s\" is missing", zone_name);
				return {};
			}

			return target::load_zone(*path);
		}

		stock_material make_stock_material(const target::Material* material, const std::unordered_set<std::uint64_t>& map_images)
		{
			stock_material stock{};
			stock.techset = hash_value(material->techniqueSet->name);
			stock.techset_common = common_techsets.contains(stock.techset);
			stock.material_type = material->unknown10;
			stock.contents = material->contents;
			stock.camera_region = material->cameraRegion;
			stock.sort_key = material->sortKey;
			stock.unknown17 = material->unknown17;
			stock.unknown1A = material->unknown1A;
			std::memcpy(stock.unknown40, material->unknown40, sizeof(stock.unknown40));
			stock.layer_count = popcount_layers(static_cast<unsigned char>(material->unknown40[3]));

			for (auto i = 0; material->textureTable && i < material->textureCount; i++)
			{
				const auto& texture = material->textureTable[i];
				const auto image = texture.image ? hash_value(texture.image->name) : 0;
				stock.textures.push_back({texture.index, image, !map_images.contains(image)});
				if (texture.index < 4 && !is_unused_layer_image(image))
				{
					stock.used_layer_count++;
				}

				stock.alpha |= texture.index == 34;
			}

			for (auto i = 0; material->constantTable && i < material->constantCount; i++)
			{
				stock.constants.push_back(material->constantTable[i]);
			}

			return stock;
		}

		std::vector<stock_material> load_stock_materials()
		{
			std::vector<stock_material> materials;

			auto previous_files = game_files::exchange(target::definition().open_files(iw9_folder()));
			const auto _ = gsl::finally([&previous_files] { game_files::set(std::move(previous_files)); });

			for (const auto* zone_name : common_techset_zones)
			{
				const auto database = db_create();
				db_scope scope(*database);
				if (const auto zone = load_iw9_zone(zone_name))
				{
					common_techsets.merge(inline_hashes(*zone, target::ASSET_TYPE_TECHNIQUE_SET));
				}
			}

			std::unordered_set<std::uint64_t> donor_available;
			{
				const auto database = db_create();
				db_scope scope(*database);
				if (const auto zone = load_iw9_zone(stock_techset_zone))
				{
					donor_available = inline_hashes(*zone, target::ASSET_TYPE_TECHNIQUE_SET);
				}
			}

			const auto database = db_create();
			db_scope scope(*database);
			const auto zone = load_iw9_zone(stock_material_zone);
			if (!zone)
			{
				return materials;
			}

			const auto map_images = inline_hashes(*zone, target::ASSET_TYPE_IMAGE);
			for (const auto& asset : zone->assets)
			{
				const auto* material = static_cast<const target::Material*>(asset.header);
				if (asset.referenced || asset.type != target::ASSET_TYPE_MATERIAL || material->unknown10 == target::MATERIAL_UNKNOWN10_DECAL_VOLUME
					|| !material->techniqueSet)
				{
					continue;
				}

				const auto techset = hash_value(material->techniqueSet->name);
				if (common_techsets.contains(techset) || donor_available.contains(techset))
				{
					materials.emplace_back(make_stock_material(material, map_images));
				}
			}

			std::unordered_map<std::uint64_t, int> uses;
			for (const auto& stock : materials)
			{
				uses[stock.techset]++;
			}

			std::ranges::stable_sort(materials, [&uses](const stock_material& a, const stock_material& b) { return uses[a.techset] > uses[b.techset]; });
			return materials;
		}

		const std::vector<stock_material>& stock_materials()
		{
			static const auto materials = load_stock_materials();
			return materials;
		}

		int convert_texture_index(const unsigned char index)
		{
			if (index < 4)
			{
				return index;
			}

			if (index >= 9 && index < 13)
			{
				return index - 5;
			}

			if (index == 68)
			{
				return 34;
			}

			return -1;
		}

		int convert_constant_index(const unsigned char index)
		{
			switch (index)
			{
			case 80:
			case 81:
			case 82:
				return index - 48;
			case 87:
			case 88:
			case 89:
			case 94:
			case 95:
				return index - 47;
			case 107:
			case 108:
			case 109:
				return index - 46;
			case 130:
			case 131:
				return index - 50;
			default:
				return -1;
			}
		}

		unsigned int convert_material_type(const unsigned int type)
		{
			return (type & 0xFFFF0000) | ((type & 0x2C) >> 1);
		}

		unsigned char convert_camera_region(const CameraRegion region)
		{
			switch (region)
			{
			case CAMERA_REGION_LIT_TRANS:
				return 1;
			case CAMERA_REGION_EMISSIVE:
				return 2;
			default:
				return 0;
			}
		}

		unsigned int convert_contents(const Material* asset)
		{
			if (asset->contents == 0x2010)
			{
				return 0x810;
			}

			if (asset->contents & 1)
			{
				return 0x2C73B6C0;
			}

			if (asset->contents)
			{
				ZONETOOL_WARNING("material \"%s\": contents 0x%X have no IW9 value", asset->name, asset->contents);
			}

			return 0;
		}

		std::optional<std::uint64_t> default_image(const unsigned char index)
		{
			if (index < 4 || (index >= 12 && index < 16) || (index >= 34 && index < 42))
			{
				return builtin_image("$white");
			}

			if (index < 8)
			{
				return identity_normal_image;
			}

			if (index < 12 || (index >= 16 && index < 20) || (index >= 30 && index < 34) || index == 50)
			{
				return builtin_image("$black");
			}

			return {};
		}

		std::map<int, const GfxImage*> get_textures(const Material* asset)
		{
			std::map<int, const GfxImage*> textures;
			std::vector<int> dropped;
			for (auto i = 0; asset->textureTable && i < asset->textureCount; i++)
			{
				const auto& texture = asset->textureTable[i];
				if (!texture.image || !texture.image->name)
				{
					continue;
				}

				if (const auto index = convert_texture_index(texture.index); index >= 0)
				{
					textures[index] = texture.image;
				}
				else if (texture.image->name[0] != '$')
				{
					dropped.push_back(texture.index);
				}
			}

			if (!dropped.empty())
			{
				std::string indexes;
				for (const auto index : dropped)
				{
					indexes += std::format(" {}", index);
				}

				ZONETOOL_WARNING("material \"%s\": IW8 texture slots%s have no IW9 slot", asset->name, indexes.data());
			}

			return textures;
		}

		int get_layer_count(const std::map<int, const GfxImage*>& textures)
		{
			auto count = 0;
			for (auto index = 0; index < 4; index++)
			{
				count += textures.contains(index);
			}

			return count;
		}

		int count_foreign_textures(const stock_material& stock, const std::map<int, const GfxImage*>& textures)
		{
			auto count = 0;
			for (const auto& texture : stock.textures)
			{
				count += !texture.common && !textures.contains(texture.index) && !default_image(texture.index);
			}

			return count;
		}

		const stock_material* find_stock_material(const Material* asset, const std::map<int, const GfxImage*>& textures)
		{
			const auto type = convert_material_type(asset->materialType);
			const auto region = convert_camera_region(asset->cameraRegion);
			const auto alpha = textures.contains(34);
			const auto layers = get_layer_count(textures);

			using filter = std::function<bool(const stock_material&)>;
			const filter filters[] =
			{
				[&](const stock_material& s) { return s.material_type == type && s.camera_region == region && s.alpha == alpha; },
				[&](const stock_material& s) { return s.material_type == type && s.camera_region == region; },
				[&](const stock_material& s) { return (s.material_type & 0xFFFF0000) == (type & 0xFFFF0000) && s.camera_region == region && s.alpha == alpha; },
				[&](const stock_material& s) { return (s.material_type & 0xFFFF0000) == (type & 0xFFFF0000) && s.camera_region == region; },
				[&](const stock_material& s) { return s.camera_region == region; },
			};

			const auto score = [&](const stock_material& s)
			{
				const auto layer_score = s.layer_count == layers ? 0 : s.layer_count > layers ? s.layer_count - layers : 10 + layers - s.layer_count;
				return std::tuple(layer_score, s.sort_key != asset->sortKey, count_foreign_textures(s, textures), std::abs(s.used_layer_count - layers));
			};

			for (const auto& accept : filters)
			{
				const stock_material* best{};
				for (const auto& stock : stock_materials())
				{
					if (accept(stock) && (!best || score(stock) < score(*best)))
					{
						best = &stock;
					}
				}

				if (best)
				{
					return best;
				}
			}

			return nullptr;
		}

		target::GfxImage* image_reference(const std::uint64_t hash, utils::memory::allocator& allocator)
		{
			const auto image = allocator.allocate<target::GfxImage>();
			image->name.value = hash;
			add_csv_row(target::type_to_string(target::ASSET_TYPE_IMAGE), ","s + target::xhash_name(image->name));
			return image;
		}

		target::GfxImage* convert_image(const GfxImage* image, utils::memory::allocator& allocator)
		{
			if (image->name[0] == '$')
			{
				return image_reference(builtin_image(image->name), allocator);
			}

			if (auto* loaded = static_cast<GfxImage*>(db_find_asset(ASSET_TYPE_IMAGE, image->name)))
			{
				gfximage::dump(loaded);
			}

			const auto result = allocator.allocate<target::GfxImage>();
			result->name = name(image->name);
			return result;
		}

		target::MaterialTextureDef* convert_textures(const Material* asset, const stock_material& stock, const std::map<int, const GfxImage*>& textures,
			utils::memory::allocator& allocator)
		{
			const auto result = allocator.allocate_array<target::MaterialTextureDef>(stock.textures.size());
			for (std::size_t i = 0; i < stock.textures.size(); i++)
			{
				const auto& texture = stock.textures[i];
				result[i].index = texture.index;
				if (const auto found = textures.find(texture.index); found != textures.end())
				{
					result[i].image = convert_image(found->second, allocator);
				}
				else if (const auto image = default_image(texture.index))
				{
					result[i].image = image_reference(*image, allocator);
				}
				else if (texture.common)
				{
					result[i].image = image_reference(texture.image, allocator);
				}
				else
				{
					ZONETOOL_WARNING("material \"%s\": IW9 texture slot %d has no image, it uses $white", asset->name, texture.index);
					result[i].image = image_reference(builtin_image("$white"), allocator);
				}
			}

			return result;
		}

		target::MaterialConstantDef* convert_constants(const Material* asset, const stock_material& stock, utils::memory::allocator& allocator)
		{
			const auto result = allocator.allocate_array<target::MaterialConstantDef>(stock.constants.size());
			std::memcpy(result, stock.constants.data(), stock.constants.size() * sizeof(target::MaterialConstantDef));
			for (auto i = 0; asset->constantTable && i < asset->constantCount; i++)
			{
				const auto& constant = asset->constantTable[i];
				const auto index = convert_constant_index(constant.index);
				for (std::size_t j = 0; index >= 0 && j < stock.constants.size(); j++)
				{
					if (result[j].index == index)
					{
						std::memcpy(result[j].literal, constant.literal, sizeof(constant.literal));
					}
				}
			}

			return result;
		}

		unsigned char get_decal_size_log2(const Material* asset)
		{
			const auto* channel = asset->decalVolumeMaterial->channels[0];
			const auto* loaded = channel ? static_cast<const GfxImage*>(db_find_asset(ASSET_TYPE_IMAGE, channel->name)) : nullptr;
			if (!loaded || !loaded->width || !loaded->height)
			{
				ZONETOOL_WARNING("material \"%s\": the decal color image size is not known, it uses 1024", asset->name);
				return 10;
			}

			return static_cast<unsigned char>(std::bit_width(static_cast<unsigned int>(std::max(loaded->width, loaded->height))) - 1);
		}

		target::GfxDecalVolumeMaterial* convert_decal_volume_material(const Material* asset, const target::XHash name, utils::memory::allocator& allocator)
		{
			const auto* source = asset->decalVolumeMaterial;
			const auto result = allocator.allocate<target::GfxDecalVolumeMaterial>();
			result->name = name;
			for (auto i = 0; i < 6; i++)
			{
				if (source->channels[i])
				{
					result->channels[i] = convert_image(source->channels[i], allocator);
				}
				else if (i >= 2)
				{
					result->channels[i] = image_reference(builtin_image(i % 2 ? "$black" : "$white"), allocator);
				}
			}

			result->flags = source->flags & 0xFF;
			std::memcpy(result->colorTint, source->colorTint, sizeof(result->colorTint));
			result->alphaDissolveParms = source->alphaDissolveParms;
			result->emissiveScale = half_float::float_to_half(source->emissiveScale);
			result->packedDisplacementScaleAndBias = source->packedDisplacementScaleAndBias;
			result->displacementCutoffDistance = source->displacementCutoffDistance;
			result->displacementCutoffFalloff = source->displacementCutoffFalloff;
			result->packedTemperatureBaseAndScale = source->packedTemperatureBaseAndScale;
			result->textureAtlasRowCount = source->textureAtlasRowCount;
			result->textureAtlasColumnCount = source->textureAtlasColumnCount;
			result->unknown86 = get_decal_size_log2(asset);
			return result;
		}

		target::Material* convert_decal_volume(const Material* asset, utils::memory::allocator& allocator)
		{
			const auto result = allocator.allocate<target::Material>();
			result->name = name(asset->name);
			result->unknown10 = target::MATERIAL_UNKNOWN10_DECAL_VOLUME;
			result->sortKey = 43;
			result->textureAtlasRowCount = 1;
			result->textureAtlasColumnCount = 1;
			result->decalVolumeMaterial = convert_decal_volume_material(asset, result->name, allocator);
			target::decal_volume_material::dump(result->decalVolumeMaterial);
			add_csv_row(target::type_to_string(target::ASSET_TYPE_DECAL_VOLUME_MATERIAL), target::xhash_name(result->name));
			return result;
		}

		target::Material* convert(const Material* asset, const stock_material& stock, const std::map<int, const GfxImage*>& textures,
			utils::memory::allocator& allocator)
		{
			const auto result = allocator.allocate<target::Material>();
			result->name = name(asset->name);
			result->contents = convert_contents(asset);
			result->surfaceFlags = asset->surfaceFlags;
			result->unknown10 = static_cast<target::MaterialUnknown10>(stock.material_type);
			result->cameraRegion = stock.camera_region;
			result->sortKey = asset->sortKey;
			result->unknown16 = asset->flags & 0x10 ? 2 : 0;
			result->unknown17 = stock.unknown17;
			result->unknown1A = stock.unknown1A;
			result->textureAtlasRowCount = asset->textureAtlasRowCount;
			result->textureAtlasColumnCount = asset->textureAtlasColumnCount;
			result->techniqueSet = allocator.allocate<target::MaterialTechniqueSet>();
			result->techniqueSet->name.value = stock.techset;
			result->textureCount = static_cast<unsigned char>(stock.textures.size());
			result->textureTable = convert_textures(asset, stock, textures, allocator);
			result->constantCount = static_cast<unsigned char>(stock.constants.size());
			result->constantTable = convert_constants(asset, stock, allocator);
			std::memcpy(result->unknown40, stock.unknown40, sizeof(result->unknown40));
			result->unknown58 = 24 + 16 * result->constantCount + 4 * result->textureCount;
			return result;
		}

		void dump_shaders(const target::loaded_zone& zone, const std::unordered_set<std::string>& shaders)
		{
			for (const auto& asset : zone.assets)
			{
				if (asset.type != target::ASSET_TYPE_VERTEXSHADER && asset.type != target::ASSET_TYPE_HULLSHADER
					&& asset.type != target::ASSET_TYPE_DOMAINSHADER && asset.type != target::ASSET_TYPE_PIXELSHADER)
				{
					continue;
				}

				const auto shader = target::get_asset_name(asset.type, asset.header);
				if (!shaders.contains(shader))
				{
					continue;
				}

				if (asset.referenced)
				{
					add_csv_row(target::type_to_string(asset.type), ","s + shader);
					continue;
				}

				switch (asset.type)
				{
				case target::ASSET_TYPE_VERTEXSHADER:
					target::vertex_shader::dump(static_cast<target::MaterialVertexShader*>(asset.header));
					break;
				case target::ASSET_TYPE_HULLSHADER:
					target::hull_shader::dump(static_cast<target::MaterialHullShader*>(asset.header));
					break;
				case target::ASSET_TYPE_DOMAINSHADER:
					target::domain_shader::dump(static_cast<target::MaterialDomainShader*>(asset.header));
					break;
				default:
					target::pixel_shader::dump(static_cast<target::MaterialPixelShader*>(asset.header));
					break;
				}

				add_csv_row(target::type_to_string(asset.type), shader);
			}
		}

		void dump_zone_donor_techsets(const target::loaded_zone& zone)
		{
			std::unordered_set<std::string> shaders;
			for (const auto& asset : zone.assets)
			{
				auto* techset = static_cast<target::MaterialTechniqueSet*>(asset.header);
				if (asset.referenced || asset.type != target::ASSET_TYPE_TECHNIQUE_SET || !donor_techsets.erase(hash_value(techset->name)))
				{
					continue;
				}

				target::technique_set::dump(techset);
				add_csv_row(target::type_to_string(target::ASSET_TYPE_TECHNIQUE_SET), target::xhash_name(techset->name));
				for (std::size_t i = 0; techset->maskedTechniques && i < target::get_technique_count(techset); i++)
				{
					const auto* technique = techset->maskedTechniques[i];
					if (!technique)
					{
						continue;
					}

					const std::pair<target::XAssetType, const void*> stages[] =
					{
						{target::ASSET_TYPE_VERTEXSHADER, technique->vertexShader},
						{target::ASSET_TYPE_HULLSHADER, technique->hullShader},
						{target::ASSET_TYPE_DOMAINSHADER, technique->domainShader},
						{target::ASSET_TYPE_PIXELSHADER, technique->pixelShader},
					};

					for (const auto& [type, shader] : stages)
					{
						if (shader)
						{
							shaders.emplace(target::get_asset_name(type, shader));
						}
					}
				}
			}

			dump_shaders(zone, shaders);
		}
	}

	target::XHash name(const char* name)
	{
		return std::string_view(name).find('*') != std::string_view::npos ? target::xhash(name) : target::xhash_named(name);
	}

	target::Material* reference(const Material* asset, utils::memory::allocator& allocator)
	{
		if (!asset)
		{
			return nullptr;
		}

		if (auto* loaded = static_cast<Material*>(db_find_asset(ASSET_TYPE_MATERIAL, asset->name)))
		{
			dump(loaded);
		}

		const auto result = allocator.allocate<target::Material>();
		result->name = name(asset->name);
		return result;
	}

	target::Material* convert(const Material* asset, utils::memory::allocator& allocator)
	{
		if (asset->decalVolumeMaterial)
		{
			return convert_decal_volume(asset, allocator);
		}

		const auto textures = get_textures(asset);
		const auto* stock = find_stock_material(asset, textures);
		if (!stock)
		{
			ZONETOOL_WARNING("material \"%s\": no stock IW9 techset for \"%s\"", asset->name,
				asset->techniqueSet && asset->techniqueSet->name ? asset->techniqueSet->name : "");
			return nullptr;
		}

		if (stock->techset_common)
		{
			add_csv_row(target::type_to_string(target::ASSET_TYPE_TECHNIQUE_SET), ","s + target::xhash_name({stock->techset}));
		}
		else
		{
			donor_techsets.emplace(stock->techset);
		}

		return convert(asset, *stock, textures, allocator);
	}

	void dump(Material* asset)
	{
		if (!dumped_materials.emplace(asset->name).second)
		{
			return;
		}

		utils::memory::allocator allocator;
		const auto converted = convert(asset, allocator);
		if (!converted)
		{
			return;
		}

		target::material::dump(converted);
		add_csv_row(target::type_to_string(target::ASSET_TYPE_MATERIAL), target::xhash_name(converted->name));
	}

	void dump_donor_techsets()
	{
		if (donor_techsets.empty())
		{
			return;
		}

		auto previous_files = game_files::exchange(target::definition().open_files(iw9_folder()));
		const auto _ = gsl::finally([&previous_files] { game_files::set(std::move(previous_files)); });

		const auto database = db_create();
		db_scope scope(*database);
		if (const auto zone = load_iw9_zone(stock_techset_zone))
		{
			dump_zone_donor_techsets(*zone);
		}

		for (const auto techset : donor_techsets)
		{
			ZONETOOL_WARNING("IW9 techset \"%s\" is not in \"%s\"", target::xhash_name({techset}).data(), stock_techset_zone);
		}

		donor_techsets.clear();
	}
}
