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

		void dump_level(const char* world_name)
		{
			namespace target = zonetool::iw5::converter::iw7;

			const auto map = utils::string::to_lower(std::filesystem::path(world_name).stem().string());
			level_script_world = world_name;
			target::level::dump_net_const_strings();
			target::level::dump_empty_fx_world(world_name);
			target::level::dump_script(std::format("scripts/mp/maps/{}/{}", map, map), level_script_source(map)); // TODO: port the IW4 level threads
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
				target::clipmap::dump(stage::clipmap::convert(header_as<source::clipMap_t>(header), allocator));
				break;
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
				target::particle_system::dump(stage::fx::convert(header_as<source::FxEffectDef>(header), allocator));
				break;
			case source::ASSET_TYPE_MATERIAL:
				target::material::dump(stage::material::convert(header_as<source::Material>(header), allocator));
				break;
			case source::ASSET_TYPE_RAWFILE:
			{
				const auto rawfile = header_as<source::RawFile>(header);
				const auto name = utils::string::to_lower(rawfile->name.get());
				if (name.ends_with(".vision") && rawfile->buffer)
				{
					target::level::dump_vision(name, source::rawfile::text(rawfile));
					break;
				}

				source::rawfile::dump(rawfile);
				if (name.ends_with("_fx.gsc") && rawfile->buffer)
				{
					level_script_sources[name] = source::rawfile::text(rawfile);
					if (!level_script_world.empty())
					{
						const auto world = level_script_world;
						dump_level(world.data());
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
