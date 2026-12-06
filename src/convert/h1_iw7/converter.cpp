#include <std_include.hpp>
#include "converter.hpp"

#include <game.hpp>
#include <utils/compression.hpp>
#include <utils/string.hpp>

#include <iw7/common/level_builder.hpp>

#include <regex>
#include <sstream>
#include <unordered_map>

namespace zonetool::convert::h1_iw7
{
	namespace
	{
		template <typename S>
		S* header_as(void* header)
		{
			return static_cast<S*>(header);
		}

		std::string rawfile_text(const zonetool::h1::RawFile* asset)
		{
			if (!asset->buffer)
			{
				return {};
			}

			if (!asset->compressedLen)
			{
				return {asset->buffer, static_cast<std::size_t>(asset->len)};
			}

			return utils::compression::zlib::decompress({asset->buffer, static_cast<std::size_t>(asset->compressedLen)});
		}

		struct vision_cache_entry
		{
			std::string vision_name;
			std::string vision_text;
			std::string fog_hdr_text;
			std::string lightsets_hdr_text;
		};

		std::unordered_map<std::string, vision_cache_entry> g_vision_cache;
		float g_sky_intensity = 4.0f;
		std::string g_sky_image_name;

		std::string map_from_path(const std::string& name, const std::string& prefix, const std::string& suffix)
		{
			if (!name.starts_with(prefix) || !name.ends_with(suffix))
			{
				return {};
			}
			return name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
		}

		std::string build_h1_fog_art_script(const std::string& fog_hdr_text)
		{
			if (fog_hdr_text.empty())
			{
				return {};
			}
			const auto clean = zonetool::iw7::level_builder::strip_script_comments(fog_hdr_text);
			auto find_num = [&](const char* field, float& out) -> bool
			{
				const std::regex re(std::string(R"(ent\.)") + field + R"(\s*=\s*([-+]?\d*\.?\d+(?:[eE][-+]?\d+)?)\s*;)", std::regex_constants::icase);
				std::smatch m;
				if (!std::regex_search(clean, m, re))
				{
					return false;
				}
				out = std::strtof(m[1].str().c_str(), nullptr);
				return true;
			};

			float start_dist = 0.0f, half_dist = 0.0f, r = 1.0f, g = 1.0f, b = 1.0f, max_op = 0.0f;
			if (!find_num("halfwayDist", half_dist) || !find_num("maxOpacity", max_op))
			{
				return {};
			}
			find_num("startDist", start_dist);
			find_num("red", r);
			find_num("green", g);
			find_num("blue", b);
			return std::format("setExpFog({}, {}, {}, {}, {}, {});", start_dist, half_dist, r, g, b, max_op);
		}

		void flush_h1_vision(const vision_cache_entry& entry)
		{
			if (entry.vision_name.empty() || entry.vision_text.empty())
			{
				return;
			}

			const auto art_script = build_h1_fog_art_script(entry.fog_hdr_text);
			zonetool::iw7::level_builder::dump_vision(entry.vision_name, entry.vision_text, art_script);

			std::string text;
			{
				const auto dump_file = std::filesystem::path(zonetool::filesystem::get_dump_path()) / entry.vision_name;
				std::ifstream rf(dump_file, std::ios::binary | std::ios::ate);
				if (rf.is_open())
				{
					const auto sz = rf.tellg();
					if (sz > 0)
					{
						text.resize(static_cast<std::size_t>(sz));
						rf.seekg(0, std::ios::beg);
						rf.read(text.data(), sz);
					}
				}
			}
			if (text.empty())
			{
				return;
			}

			auto set_key = [&](const std::string& key, const std::string& val)
			{
				const std::regex re("(^|\\r?\\n)" + key + R"(\s+"[^"]*")");
				if (std::regex_search(text, re))
				{
					text = std::regex_replace(text, re, "$1" + key + " \"" + val + "\"");
				}
			};

			set_key("lmhLowBalance", "0 0 0");
			set_key("lmhLowSaturation", "0");
			set_key("lmhMidBalance", "0 0 0");
			set_key("lmhMidSaturation", "0");
			set_key("lmhHighBalance", "0 0 0");
			set_key("lmhHighSaturation", "0");
			constexpr float max_iw7_sky_intensity = 10.0f;
			set_key("r_hdrSkyIntensity", std::format("{}", std::min(g_sky_intensity, max_iw7_sky_intensity)));
			set_key("fogSkyIntensity", "0");
			set_key("tonemapExposure", "10");
			set_key("veilStrength", "0.05");

			if (!entry.fog_hdr_text.empty())
			{
				const auto clean = zonetool::iw7::level_builder::strip_script_comments(entry.fog_hdr_text);
				auto find_num = [&](const char* field, float& out) -> bool
				{
					const std::regex re(std::string(R"(ent\.)") + field + R"(\s*=\s*([-+]?\d*\.?\d+(?:[eE][-+]?\d+)?)\s*;)", std::regex_constants::icase);
					std::smatch m;
					if (!std::regex_search(clean, m, re)) return false;
					out = std::strtof(m[1].str().c_str(), nullptr);
					return true;
				};
				float half_dist = 0.0f, max_op = 0.0f;
				if (find_num("halfwayDist", half_dist) && half_dist > 0.0f)
				{
					set_key("fogDensity", std::format("{}", std::max(half_dist * 6.0f, 30000.0f)));
				}
				if (find_num("maxOpacity", max_op))
				{
					set_key("fogMaxOpacity", std::format("{}", std::clamp(max_op * 0.3f, 0.0f, 0.35f)));
				}
				set_key("fogColorIntensity", "2.0");
			}

			if (!entry.lightsets_hdr_text.empty())
			{
				const std::unordered_map<std::string, std::string> lightset_keys =
				{
					{"tonemap", "tonemapMode"},
					{"tonemapauto", "tonemapAuto"},
					{"tonemapautoexposureadjust", "tonemapAutoExposureAdjust"},
					{"tonemapexposureadjust", "tonemapExposureAdjust"},
					{"tonemapmaxexposure", "tonemapMaxExposure"},
					{"tonemapadaptspeed", "tonemapAdaptSpeed"},
					{"tonemapdarkev", "tonemapDarkEv"},
					{"tonemapmidev", "tonemapMidEv"},
					{"tonemaplightev", "tonemapLightEv"},
					{"tonemapdarkexposureadjust", "tonemapDarkExposureAdjust"},
					{"tonemapmidexposureadjust", "tonemapMidExposureAdjust"},
					{"tonemaplightexposureadjust", "tonemapLightExposureAdjust"},
					{"tonemapminexposureadjust", "tonemapMinExposureAdjust"},
					{"tonemapmaxexposureadjust", "tonemapMaxExposureAdjust"},
					{"tonemapwhite", "tonemapWhitePoint"},
					{"tonemapblack", "tonemapBlackPoint"},
					{"tonemapshoulder", "tonemapShoulder"},
					{"tonemapcrossover", "tonemapCrossover"},
					{"tonemaptoe", "tonemapToe"},
					{"veilstrength", "veilStrength"},
				};

				std::istringstream ss(entry.lightsets_hdr_text);
				std::string line;
				while (std::getline(ss, line))
				{
					if (!line.empty() && line.back() == '\r') line.pop_back();
					const auto comma = line.find(',');
					if (comma == std::string::npos || comma + 1 == line.size())
					{
						continue;
					}

					const auto key = utils::string::to_lower(line.substr(0, comma));
					const auto val = line.substr(comma + 1);
					if (key == "tonemaplockautoexposureadjust")
					{
						set_key("tonemapAutoExposureAdjustCurve", val == "0" ? "1" : "0");
					}
					else if (const auto target = lightset_keys.find(key); target != lightset_keys.end())
					{
						set_key(target->second, val);
					}
				}
			}

			zonetool::filesystem::file wf(entry.vision_name);
			wf.open("wb");
			wf.write(text);
			wf.close();
		}

		std::unordered_map<std::string, std::string> g_level_scripts;
		std::string g_level_world;

		void dump_level(const char* world_name)
		{
			namespace level = zonetool::iw7::level_builder;
			namespace target = zonetool::h1::converter::iw7;

			g_level_world = world_name;
			const auto map = utils::string::to_lower(std::filesystem::path(world_name).stem().string());
			const auto effects = target::particle_system::port_createfx(g_level_scripts[std::format("maps/mp/{}_fx.gsc", map)],
				g_level_scripts[std::format("maps/createfx/{}_fx.gsc", map)]);
			level::dump_net_const_strings();
			level::dump_script(std::format("scripts/mp/maps/{}/{}", map, map), std::format(R"(main()
{{{}
    scripts\mp\load::main();
    scripts\mp\compass::setupminimap( "compass_map_{}" );
    game["attackers"] = "allies";
    game["defenders"] = "axis";
    game["allies_outfit"] = "urban";
    game["axis_outfit"] = "woodland";
}}
)", effects, map)); // TODO: port the H1 ambient sound and level threads
		}

		void dump_asset(const std::int32_t type, void* header)
		{
			namespace source = zonetool::h1;
			namespace target = zonetool::h1::converter::iw7;

			switch (type)
			{
			case source::ASSET_TYPE_IMAGE:
			{
				const auto img = header_as<source::GfxImage>(header);
				target::particle_system::mark_dumped_image(img->name);
				target::gfximage::dump(img);
				break;
			}
			case source::ASSET_TYPE_MATERIAL:
			{
				const auto material = header_as<source::Material>(header);
				target::particle_system::mark_dumped_material(material->name);
				if (material->techniqueSet && material->techniqueSet->name
					&& std::string_view(material->techniqueSet->name).starts_with("wc_sky") && material->constantCount == 1)
				{
					g_sky_intensity = material->constantTable[0].literal[0];
					if (material->textureCount >= 1 && material->textureTable && material->textureTable[0].u.image
						&& material->textureTable[0].u.image->name)
					{
						g_sky_image_name = material->textureTable[0].u.image->name;
					}
					ZONETOOL_INFO("sky material \"%s\" constant \"%.12s\" = %g", material->name, material->constantTable[0].name, g_sky_intensity);
					for (const auto& [map, entry] : g_vision_cache)
					{
						flush_h1_vision(entry);
					}
				}
				target::material::dump(material);
				break;
			}
			case source::ASSET_TYPE_XMODEL:
			{
				const auto mdl = header_as<source::XModel>(header);
				target::particle_system::mark_dumped_model(mdl->name);
				target::xmodel::dump(mdl);
				break;
			}
			case source::ASSET_TYPE_XMODEL_SURFS:
			{
				const auto surfs = header_as<source::XModelSurfs>(header);
				target::particle_system::mark_dumped_surfs(surfs->name);
				target::xsurface::dump(surfs);
				break;
			}
			case source::ASSET_TYPE_PATHDATA:
				target::path_data::dump(header_as<source::PathData>(header));
				break;
			case source::ASSET_TYPE_CLIPMAP:
				target::clip_map::dump(header_as<source::clipMap_t>(header));
				break;
			case source::ASSET_TYPE_COMWORLD:
				target::com_world::dump(header_as<source::ComWorld>(header));
				break;
			case source::ASSET_TYPE_FX:
				target::particle_system::dump(header_as<source::FxEffectDef>(header));
				break;
			case source::ASSET_TYPE_FXWORLD:
				target::fx_world::dump(header_as<source::FxWorld>(header));
				break;
			case source::ASSET_TYPE_GFXWORLD:
			{
				const auto world = header_as<source::GfxWorld>(header);
				target::gfx_world::dump(world);
				dump_level(world->name);
				break;
			}
			case source::ASSET_TYPE_GLASSWORLD:
				target::glass_world::dump(header_as<source::GlassWorld>(header));
				break;
			case source::ASSET_TYPE_LOCALIZE_ENTRY:
				source::localize::dump(header_as<source::LocalizeEntry>(header));
				break;
			case source::ASSET_TYPE_RAWFILE:
			{
				const auto rawfile = header_as<source::RawFile>(header);
				const auto name = utils::string::to_lower(rawfile->name);
				if (name.starts_with("vision/") && name.ends_with(".vision"))
				{
					const auto map = map_from_path(name, "vision/", ".vision");
					auto& entry = g_vision_cache[map];
					entry.vision_name = name;
					entry.vision_text = rawfile_text(rawfile);
					flush_h1_vision(entry);
					break;
				}
				if (const auto map = map_from_path(name, "maps/createart/", "_fog_hdr.gsc"); !map.empty())
				{
					auto& entry = g_vision_cache[map];
					entry.fog_hdr_text = rawfile_text(rawfile);
					flush_h1_vision(entry);
				}
				if (name.ends_with("_fx.gsc") && (name.starts_with("maps/mp/") || name.starts_with("maps/createfx/")))
				{
					g_level_scripts[name] = rawfile_text(rawfile);
					if (!g_level_world.empty())
					{
						const auto world = g_level_world;
						dump_level(world.data());
					}
				}

				source::rawfile::dump(rawfile);
				break;
			}
			case source::ASSET_TYPE_STRINGTABLE:
			{
				const auto* st = header_as<source::StringTable>(header);
				if (st && st->name)
				{
					const auto name = utils::string::to_lower(st->name);
					if (const auto map = map_from_path(name, "maps/createart/", "_lightsets_hdr.csv"); !map.empty())
					{
						std::string csv;
						for (int r = 0; r < st->rowCount; r++)
						{
							for (int c = 0; c < st->columnCount; c++)
							{
								if (c > 0) csv.push_back(',');
								const auto* val = st->values[r * st->columnCount + c].string;
								if (val) csv.append(val);
							}
							csv.push_back('\n');
						}
						auto& entry = g_vision_cache[map];
						entry.lightsets_hdr_text = std::move(csv);
						flush_h1_vision(entry);
					}
				}
				source::string_table::dump(header_as<source::StringTable>(header));
				break;
			}
			case source::ASSET_TYPE_STRUCTURED_DATA_DEF:
				source::structured_data_def_set::dump(header_as<source::StructuredDataDefSet>(header));
				break;
			case source::ASSET_TYPE_TTF:
				source::ttf_def::dump(header_as<source::TTFDef>(header));
				break;
			default:
				break;
			}
		}
		void finish(const std::string&)
		{
			namespace source = zonetool::h1;
			namespace target = zonetool::h1::converter::iw7;

			if (g_sky_intensity > 10.0f && !g_sky_image_name.empty())
			{
				if (auto* sky_img = source::db_find_x_asset_header_safe(source::ASSET_TYPE_IMAGE, g_sky_image_name.c_str()).image)
				{
					target::gfximage::dump_scaled_bc6h_cube(sky_img, g_sky_intensity / 10.0f);
				}
			}

			target::particle_system::finish();
			g_vision_cache.clear();
			g_level_scripts.clear();
			g_level_world.clear();
			g_sky_intensity = 4.0f;
			g_sky_image_name.clear();
		}

		std::vector<std::string> required_zones(const std::string&)
		{
			return {"common_core_mp", "patch_common_core_mp", "common_mp", "patch_common_mp"};
		}
	}

	const converter& definition()
	{
		static const converter h1_iw7
		{
			.source = "h1",
			.target = "iw7",
			.dump_asset = dump_asset,
			.finish = finish,
			.required_zones = required_zones,
		};

		return h1_iw7;
	}
}
