#include <std_include.hpp>
#include "converter.hpp"

#include <game.hpp>
#include <utils/string.hpp>
#include <formats/iwd.hpp>

#include <iw4_iw5/assets/clipmap.hpp>
#include <iw4_iw5/assets/comworld.hpp>
#include <iw4_iw5/assets/fx.hpp>
#include <iw4_iw5/assets/game_world.hpp>
#include <iw4_iw5/assets/gfx_image.hpp>
#include <iw4_iw5/assets/gfxworld.hpp>
#include <iw4_iw5/assets/material.hpp>
#include <iw4_iw5/assets/xanim_parts.hpp>
#include <iw4_iw5/assets/xmodel.hpp>
#include <iw5_iw7/assets/clipmap.hpp>
#include <iw5_iw7/assets/comworld.hpp>
#include <iw5_iw7/assets/gfx_image.hpp>
#include <iw5_iw7/assets/gfxworld.hpp>
#include <iw5_iw7/assets/glass_world.hpp>
#include <iw5_iw7/assets/level.hpp>
#include <iw5_iw7/assets/material.hpp>
#include <iw5_iw7/assets/particle_system.hpp>
#include <iw5_iw7/assets/xanim_parts.hpp>
#include <iw5_iw7/assets/xmodel.hpp>

namespace zonetool::convert::iw4_iw7
{
	namespace
	{
		template <typename S>
		S* header_as(void* header)
		{
			return static_cast<S*>(header);
		}

		std::unordered_map<std::string, std::string> level_script_sources;
		std::unordered_map<std::string, std::string> zone_visions;
		std::string level_script_world;

		std::string level_script_source(const std::string& map)
		{
			namespace target = zonetool::iw5::converter::iw7;

			const auto fx = target::level::port_fx(level_script_sources[std::format("maps/mp/{}_fx.gsc", map)],
				level_script_sources[std::format("maps/createfx/{}_fx.gsc", map)]);

			return std::format(R"(main()
{{{}
    scripts\mp\load::main();
    scripts\mp\compass::setupminimap( "compass_map_{}" );
    game["attackers"] = "allies";
    game["defenders"] = "axis";
    game["allies_outfit"] = "urban";
    game["axis_outfit"] = "woodland";
}}
)", fx, map);
		}

		void dump_level_vision(const char* world_name)
		{
			namespace target = zonetool::iw5::converter::iw7;

			const auto map = utils::string::to_lower(std::filesystem::path(world_name).stem().string());
			const auto name = std::format("vision/{}.vision", map);
			const auto zone_vision = zone_visions.find(name);
			const auto db_vision = zone_vision == zone_visions.end()
				? static_cast<zonetool::iw4::RawFile*>(zonetool::db_find_asset(zonetool::iw4::ASSET_TYPE_RAWFILE, name))
				: nullptr;
			const auto vision_text = zone_vision != zone_visions.end() ? zone_vision->second
				: (db_vision && db_vision->buffer ? zonetool::iw4::rawfile::text(db_vision) : iwd::read_file(name));
			const auto art_it = level_script_sources.find(std::format("maps/createart/{}_art.gsc", map));
			const auto gsc_it = level_script_sources.find(std::format("maps/mp/{}.gsc", map));
			const auto& art_script = art_it != level_script_sources.end() ? art_it->second
				: (gsc_it != level_script_sources.end() ? gsc_it->second : std::string{});
			target::level::dump_vision(name, vision_text, art_script);
		}

		void dump_level(const char* world_name)
		{
			namespace target = zonetool::iw5::converter::iw7;

			const auto map = utils::string::to_lower(std::filesystem::path(world_name).stem().string());
			level_script_world = world_name;
			target::level::dump_net_const_strings();
			target::level::dump_empty_fx_world(world_name);
			target::level::dump_script(std::format("scripts/mp/maps/{}/{}", map, map), level_script_source(map)); // TODO: port the IW4 level threads
			dump_level_vision(world_name);
		}

		void dump_asset(const std::int32_t type, void* header)
		{
			namespace source = zonetool::iw4;
			namespace stage = zonetool::iw4::converter::iw5;
			namespace target = zonetool::iw5::converter::iw7;

			x86::allocator allocator;
			target::gfx_image::read_file = iwd::read_file;

			switch (type)
			{
			case source::ASSET_TYPE_XANIMPARTS:
				target::xanim_parts::dump(stage::xanim_parts::convert(header_as<source::XAnimParts>(header)));
				break;
			case source::ASSET_TYPE_XMODEL:
				target::xmodel::dump(stage::xmodel::convert(header_as<source::XModel>(header), allocator));
				break;
			case source::ASSET_TYPE_IMAGE:
				target::gfx_image::dump(stage::gfx_image::convert(header_as<source::GfxImage>(header)));
				break;
			case source::ASSET_TYPE_COMWORLD:
				target::comworld::dump(stage::comworld::convert(header_as<source::ComWorld>(header), allocator));
				break;
			case source::ASSET_TYPE_CLIPMAP_SP:
			case source::ASSET_TYPE_CLIPMAP_MP:
			{
				const auto clipmap = header_as<source::clipMap_t>(header);
				target::clipmap::dump(stage::clipmap::convert(clipmap, allocator));

				std::unordered_set<source::XModel*> written;
				for (auto list = 0; list < 2; list++)
				{
					const auto definitions = clipmap->dynEntDefList[list].get();
					for (auto i = 0; definitions && i < clipmap->dynEntCount[list]; i++)
					{
						const auto model = definitions[i].xModel.get();
						if (!model || !model->name || model->physCollmap
							|| !target::xmodel::wants_dynamic_box(model->name.get(), nullptr)
							|| !written.insert(model).second)
						{
							continue;
						}

						target::xmodel::dump(stage::xmodel::convert(model, allocator));
					}
				}
				break;
			}
			case source::ASSET_TYPE_GFXWORLD:
			{
				const auto world = stage::gfxworld::convert(header_as<source::GfxWorld>(header), allocator);
				target::gfxworld::dump(world);
				dump_level(world->name.get());
				break;
			}
			case source::ASSET_TYPE_GAMEWORLD_MP:
				target::glass_world::dump(stage::game_world::convert(header_as<source::GameWorldMp>(header), allocator));
				break;
			case source::ASSET_TYPE_FX:
			{
				const auto effect = header_as<source::FxEffectDef>(header);
				target::particle_system::dump(stage::fx::convert(effect, allocator));

				const auto elements = effect->elemDefs.get();
				const auto element_count = effect->elemDefCountLooping + effect->elemDefCountOneShot + effect->elemDefCountEmission;
				std::unordered_set<source::XModel*> written;
				for (auto e = 0; elements && e < element_count; e++)
				{
					const auto& element = elements[e];
					if (element.elemType != source::FX_ELEM_TYPE_MODEL)
					{
						continue;
					}

					for (auto v = 0; v < element.visualCount; v++)
					{
						const auto visuals = element.visualCount > 1 ? element.visuals.array.get() : nullptr;
						const auto model = element.visualCount > 1 ? (visuals ? visuals[v].xmodel.get() : nullptr) : element.visuals.instance.xmodel.get();
						if (!model || !model->name || model->physCollmap
							|| !target::xmodel::wants_dynamic_box(model->name.get(), nullptr)
							|| !written.insert(model).second)
						{
							continue;
						}

						target::xmodel::dump(stage::xmodel::convert(model, allocator));
					}
				}
				break;
			}
			case source::ASSET_TYPE_MATERIAL:
				target::material::dump(stage::material::convert(header_as<source::Material>(header), allocator));
				break;
			case source::ASSET_TYPE_RAWFILE:
			{
				const auto rawfile = header_as<source::RawFile>(header);
				const auto name = utils::string::to_lower(rawfile->name.get());
				if (name.ends_with(".vision") && rawfile->buffer)
				{
					zone_visions[name] = source::rawfile::text(rawfile);
					target::level::dump_vision(name, zone_visions[name]);
					break;
				}

				source::rawfile::dump(rawfile);
				if (name.ends_with(".gsc") && rawfile->buffer)
				{
					level_script_sources[name] = source::rawfile::text(rawfile);
					if (!level_script_world.empty())
					{
						const auto map = utils::string::to_lower(std::filesystem::path(level_script_world).stem().string());
						if (name.ends_with("_fx.gsc"))
						{
							const auto world = level_script_world;
							dump_level(world.data());
						}
						else if (name == std::format("maps/createart/{}_art.gsc", map) || name == std::format("maps/mp/{}.gsc", map))
						{
							dump_level_vision(level_script_world.data());
						}
					}
				}
				break;
			}
			case source::ASSET_TYPE_STRINGTABLE:
				source::string_table::dump(header_as<source::StringTable>(header));
				break;
			default:
				break;
			}
		}

		std::vector<std::string> required_zones(const std::string&)
		{
			return {"common_mp"};
		}
	}

	const converter& definition()
	{
		static const converter iw4_iw7
		{
			.source = "iw4",
			.target = "iw7",
			.dump_asset = dump_asset,
			.required_zones = required_zones,
		};

		return iw4_iw7;
	}
}
