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
			set_key("r_hdrSkyIntensity", std::format("{}", g_sky_intensity));
			set_key("fogSkyIntensity", "0");
			set_key("tonemapExposure", "10");
			set_key("tonemapMaxExposure", "9.8");
			set_key("tonemapExposureAdjust", "0");
			set_key("tonemapDarkEv", "9");
			set_key("tonemapMidEv", "11");
			set_key("tonemapLightEv", "14");
			set_key("tonemapDarkExposureAdjust", "0");
			set_key("tonemapMidExposureAdjust", "0");
			set_key("tonemapLightExposureAdjust", "0");
			set_key("tonemapMinExposureAdjust", "-1");
			set_key("tonemapMaxExposureAdjust", "1");
			set_key("tonemapWhitePoint", "512");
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
				std::istringstream ss(entry.lightsets_hdr_text);
				std::string line;
				while (std::getline(ss, line))
				{
					if (!line.empty() && line.back() == '\r') line.pop_back();
					const auto comma = line.find(',');
					if (comma != std::string::npos && utils::string::to_lower(line.substr(0, comma)) == "veilstrength")
					{
						const auto val = line.substr(comma + 1);
						if (!val.empty()) set_key("veilStrength", val);
					}
				}
			}

			zonetool::filesystem::file wf(entry.vision_name);
			wf.open("wb");
			wf.write(text);
			wf.close();
		}

		void dump_level(const char* world_name)
		{
			namespace level = zonetool::iw7::level_builder;

			const auto map = utils::string::to_lower(std::filesystem::path(world_name).stem().string());
			level::dump_net_const_strings();
			level::dump_script(std::format("scripts/mp/maps/{}/{}", map, map), std::format(R"(main()
{{
    scripts\mp\load::main();
    scripts\mp\compass::setupminimap( "compass_map_{}" );
    game["attackers"] = "allies";
    game["defenders"] = "axis";
    game["allies_outfit"] = "urban";
    game["axis_outfit"] = "woodland";
}}
)", map)); // TODO: port the H1 createfx, ambient sound and level threads
		}

		void dump_asset(const std::int32_t type, void* header)
		{
			namespace source = zonetool::h1;
			namespace target = zonetool::h1::converter::iw7;

			switch (type)
			{
			case source::ASSET_TYPE_IMAGE:
				target::gfximage::dump(header_as<source::GfxImage>(header));
				break;
			case source::ASSET_TYPE_MATERIAL:
			{
				const auto material = header_as<source::Material>(header);
				if (material->techniqueSet && material->techniqueSet->name
					&& std::string_view(material->techniqueSet->name).starts_with("wc_sky") && material->constantCount == 1)
				{
					g_sky_intensity = material->constantTable[0].literal[0];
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
				target::xmodel::dump(header_as<source::XModel>(header));
				break;
			case source::ASSET_TYPE_XMODEL_SURFS:
				target::xsurface::dump(header_as<source::XModelSurfs>(header));
				break;
			case source::ASSET_TYPE_PATHDATA:
				target::path_data::dump(header_as<source::PathData>(header));
				break;
			case source::ASSET_TYPE_CLIPMAP:
				target::clip_map::dump(header_as<source::clipMap_t>(header));
				break;
			case source::ASSET_TYPE_COMWORLD:
				target::com_world::dump(header_as<source::ComWorld>(header));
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
	}

	const converter& definition()
	{
		static const converter h1_iw7
		{
			.source = "h1",
			.target = "iw7",
			.dump_asset = dump_asset,
		};

		return h1_iw7;
	}
}
