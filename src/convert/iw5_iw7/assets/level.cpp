#include <std_include.hpp>

#include "../include.hpp"
#include "level.hpp"
#include "particle_system.hpp"

#include <iw7/assets/netconststrings.hpp>
#include <iw7/assets/fxworld.hpp>
#include <iw7/assets/glassworld.hpp>
#include <iw7/assets/scriptfile.hpp>

#include <utils/compression.hpp>
#include <utils/string.hpp>

#include <map>
#include <set>
#include <unordered_set>

#include <xsk/gsc/engine/iw7.hpp>

namespace zonetool::iw5::converter::iw7
{
	namespace level
	{
		namespace
		{
			struct vision_key
			{
				const char* key;
				const char* value;
			};

			const vision_key vision_schema[] =
			{
				{"colorizationSetCurveLowMin", "0"},
				{"colorizationSetCurveLowMax", "1"},
				{"colorizationSetCurveHighMin", "1"},
				{"colorizationSetCurveHighMax", "0"},
				{"colorizationSetCurveMidMidpoint", "0.5"},
				{"colorizationSetCurveMidRange", "0"},
				{"colorizationSetCurveMidFalloff", "0.5"},
				{"lmhLowScale", "1 1 1"},
				{"lmhLowBalance", "0 0 0"},
				{"lmhLowSaturation", "0"},
				{"lmhMidScale", "1 1 1"},
				{"lmhMidBalance", "0 0 0"},
				{"lmhMidSaturation", "0"},
				{"lmhHighScale", "1 1 1"},
				{"lmhHighBalance", "0 0 0"},
				{"lmhHighSaturation", "0"},
				{"lmhBalancePreserveLum", "1"},
				{"levelsInMin", "0"},
				{"levelsInGamma", "1"},
				{"levelsInMax", "255"},
				{"levelsOutMin", "0"},
				{"levelsOutMax", "255"},
				{"r_primaryLightTweakDiffuseStrength", "1"},
				{"r_primaryLightTweakSpecularStrength", "1"},
				{"r_charLightAmbient", "1 1 1"},
				{"r_volumeLightScatter", "0"},
				{"r_volumeLightScatterLinearAtten", "1"},
				{"r_volumeLightScatterQuadraticAtten", "0"},
				{"r_volumeLightScatterAngularAtten", "0.25"},
				{"r_volumeLightScatterDepthAttenNear", "0"},
				{"r_volumeLightScatterDepthAttenFar", "0"},
				{"r_volumeLightScatterBackgroundDistance", "100000"},
				{"r_volumeLightScatterColor", "0.2 0.2 0.2"},
				{"r_ssaoStrength", "1"},
				{"r_mdaoCullDistance", "1000"},
				{"r_mdaoFadeoutDistance", "900"},
				{"r_mdaoBoneSizeThreshold", "150"},
				{"r_glare_normalStart", "0.125"},
				{"r_glare_normalEnd", "0.75"},
				{"r_glare_normalPower", "1"},
				{"r_glare_normalAmount", "0"},
				{"r_glare_mirrorStart", "0.125"},
				{"r_glare_mirrorEnd", "0.75"},
				{"r_glare_mirrorPower", "1"},
				{"r_glare_mirrorAmount", "0"},
				{"r_rimLightScale", "8"},
				{"r_rimLightStartDistance", "100"},
				{"r_rimLightDistance", "900"},
				{"r_rimLightFill", "2"},
				{"r_EVCompBounds", "0"},
				{"r_EVCompGrayReference", "0.18"},
				{"r_hdrSkyIntensity", "1"},
				{"r_hdrSkyColorTint", "1 1 1"},
				{"r_skyBlendAmount", "0"},
				{"r_skyBlendFeather", "0.001"},
				{"fogDensity", "50000"},
				{"fogStartDist", "0"},
				{"fogColorIntensity", "1"},
				{"fogColor", "1 1 1"},
				{"fogMaxOpacity", "0"},
				{"fogSunDensity", "50000"},
				{"fogSunColorIntensity", "0"},
				{"fogSunColor", "1 1 1"},
				{"fogSunBeginFadeAngle", "0"},
				{"fogSunEndFadeAngle", "55"},
				{"fogSunDir", "0 0 -1"},
				{"fogSkyIntensity", "0"},
				{"fogSkyMinAngle", "0"},
				{"fogSkyMaxAngle", "90"},
				{"tonemapMode", "2"},
				{"tonemapAuto", "1"},
				{"tonemapAutoExposureAdjustCurve", "0"},
				{"tonemapExposure", "10"},
				{"tonemapAutoExposureAdjust", "0"},
				{"tonemapMaxExposure", "9.75"},
				{"tonemapExposureAdjust", "0"},
				{"tonemapAdaptSpeed", "0.05"},
				{"tonemapBlackPoint", "0"},
				{"tonemapWhitePoint", "512.0"},
				{"tonemapCrossover", "2"},
				{"tonemapShoulder", "0.96"},
				{"tonemapToe", "0.05"},
				{"tonemapDarkEv", "2.84"},
				{"tonemapMidEv", "7.823"},
				{"tonemapLightEv", "12.81"},
				{"tonemapDarkExposureAdjust", "-0.1"},
				{"tonemapMidExposureAdjust", "0"},
				{"tonemapLightExposureAdjust", "0.1"},
				{"tonemapMinExposureAdjust", "-3.17"},
				{"tonemapMaxExposureAdjust", "2.3"},
				{"tonemapGrainStrength", "0.07"},
				{"chromaRadius", "0"},
				{"chromaStrength", "0"},
				{"chromaAberration", "0"},
				{"r_dustHeading", "0"},
				{"r_dustPitch", "-90"},
				{"r_dustTiling", "0.1"},
				{"r_dustIntensity", "0"},
				{"r_dustPowerCurv", "1"},
				{"r_dustSmoothMin", "0.5"},
				{"r_dustSmoothMax", "1"},
				{"analogRewindAmount", "0"},
				{"analogInterferenceAmount", "0"},
				{"analogCrtEffectAmount", "0"},
				{"analogRollEffectAmount", "0"},
				{"analogChromaSeparationEffectAmount", "0"},
				{"toneWhitePoint", "1 1 1"},
				{"veilStrength", "0.02"},
				{"volumetricAirDensity", "0.02"},
				{"volumetricAbsorption", "0"},
				{"volumetricAlbedo", "1 1 1"},
				{"volumetricSunBrightness", "0"},
				{"volumetricSpotBrightness", "0"},
				{"volumetricAmbientBrightness", "0"},
				{"volumetricSunAnisotropy", "0.8"},
				{"sunshadowTransmissiveTint", "0 0 0"},
				{"sunshadowSoftness", "0"},
				{"sunshadowSampleSizeNear", "0.99"},
				{"cloudShadowScale", "1"},
				{"cloudShadowScrollRate", "0"},
				{"cloudShadowScrollHeading", "0"},
				{"cloudShadowOpacity", "0"},
				{"cloudShadowLowThreshold", "0"},
				{"cloudShadowHighThreshold", "1"},
			};

			using vision_values = std::vector<std::pair<std::string, std::string>>;

			vision_values parse_vision(const std::string& text)
			{
				vision_values result;
				std::istringstream stream(text);
				std::string line;
				while (std::getline(stream, line))
				{
					if (!line.empty() && line.back() == '\r')
					{
						line.pop_back();
					}

					const auto key_start = line.find_first_not_of(" \t");
					if (key_start == std::string::npos || line.compare(key_start, 2, "//") == 0)
					{
						continue;
					}

					const auto key_end = line.find_first_of(" \t", key_start);
					if (key_end == std::string::npos)
					{
						continue;
					}

					const auto value_start = line.find_first_not_of(" \t", key_end);
					if (value_start == std::string::npos)
					{
						continue;
					}

					std::string value;
					if (line[value_start] == '"')
					{
						const auto close = line.find('"', value_start + 1);
						value = line.substr(value_start + 1, close == std::string::npos ? std::string::npos : close - value_start - 1);
					}
					else
					{
						const auto value_end = line.find_first_of(" \t", value_start);
						value = line.substr(value_start, value_end == std::string::npos ? std::string::npos : value_end - value_start);
					}

					result.emplace_back(line.substr(key_start, key_end - key_start), value);
				}
				return result;
			}

			std::string* find_vision_key(vision_values& values, const char* key)
			{
				for (auto& [name, value] : values)
				{
					if (_stricmp(name.data(), key) == 0)
					{
						return &value;
					}
				}
				return nullptr;
			}

			std::string strip_script_comments(const std::string& text)
			{
				std::string result;
				for (std::size_t i = 0; i < text.size(); i++)
				{
					if (text[i] == '"')
					{
						const auto begin = i++;
						while (i < text.size() && text[i] != '"')
						{
							i += text[i] == '\\' ? 2 : 1;
						}
						result.append(text, begin, i - begin + 1);
					}
					else if (text.compare(i, 2, "//") == 0)
					{
						i = std::min(text.find('\n', i), text.size()) - 1;
					}
					else if (text.compare(i, 2, "/*") == 0)
					{
						const auto end = text.find("*/", i + 2);
						i = end == std::string::npos ? text.size() : end + 1;
					}
					else
					{
						result.push_back(text[i]);
					}
				}

				return result;
			}

			float vision_float(const std::string& text, const float fallback)
			{
				char* end = nullptr;
				const auto result = std::strtof(text.data(), &end);
				return end == text.data() ? fallback : result;
			}

			void map_film(vision_values& source, vision_values& result)
			{
				const auto* enable = find_vision_key(source, "r_filmEnable");
				if (!enable || vision_float(*enable, 0.0f) == 0.0f)
				{
					return;
				}

				const std::pair<const char*, const char*> tints[] =
				{
					{"r_filmDarkTint", "lmhLowScale"},
					{"r_filmMediumTint", "lmhMidScale"},
					{"r_filmLightTint", "lmhHighScale"},
				};

				for (const auto& [from, to] : tints)
				{
					if (const auto* tint = find_vision_key(source, from))
					{
						*find_vision_key(result, to) = *tint;
					}
				}

				const auto desat_key = find_vision_key(source, "r_filmDesaturation");
				const auto contrast_key = find_vision_key(source, "r_filmContrast");
				const auto brightness_key = find_vision_key(source, "r_filmBrightness");
				const auto desat = desat_key ? vision_float(*desat_key, 0.0f) : 0.0f;
				const auto contrast = contrast_key ? vision_float(*contrast_key, 1.0f) : 1.0f;
				const auto brightness = brightness_key ? vision_float(*brightness_key, 0.0f) : 0.0f;

				if (desat_key || contrast_key)
				{
					const auto net_sat = (1.0f - desat) * contrast;
					const auto saturation = std::format("{:.1f}", std::clamp((net_sat - 1.0f) * 100.0f, -100.0f, 35.0f));
					*find_vision_key(result, "lmhLowSaturation") = saturation;
					*find_vision_key(result, "lmhMidSaturation") = saturation;
					*find_vision_key(result, "lmhHighSaturation") = saturation;
				}

				if (brightness != 0.0f)
				{
					const auto ev_adjust = std::clamp(brightness * 2.5f, -0.5f, 0.6f);
					*find_vision_key(result, "tonemapExposureAdjust") = std::format("{:.2f}", ev_adjust);
				}
			}

			void map_art_fog(const std::string& art_script, vision_values& result)
			{
				if (art_script.empty())
				{
					return;
				}

				const auto clean = strip_script_comments(art_script);
				const std::regex fog_disable(R"(set(?:dev)?dvar\s*\(\s*"scr_fog_disable"\s*,\s*"?1"?\s*\))", std::regex_constants::icase);
				if (std::regex_search(clean, fog_disable))
				{
					return;
				}

				std::smatch match;
				const std::regex exp_fog(R"(setExpFog\s*\(([^)]+)\))", std::regex_constants::icase);
				if (!std::regex_search(clean, match, exp_fog))
				{
					return;
				}

				std::vector<float> args;
				std::istringstream stream(match[1].str());
				std::string token;
				while (std::getline(stream, token, ','))
				{
					char* end = nullptr;
					const auto value = std::strtof(token.data(), &end);
					if (end == token.data())
					{
						return;
					}
					args.push_back(value);
				}

				if (args.size() < 6)
				{
					return;
				}

				const auto start_dist = args[0];
				const auto half_dist = args[1];
				const auto r = args[2];
				const auto g = args[3];
				const auto b = args[4];
				const auto max_opacity = args.size() >= 7 ? args[5] : 1.0f;

				if (half_dist > 0.0f && max_opacity > 0.0f)
				{
					*find_vision_key(result, "fogStartDist") = std::format("{}", start_dist);
					*find_vision_key(result, "fogDensity") = std::format("{}", std::clamp(half_dist, 1.0f, 70000.0f));
					*find_vision_key(result, "fogColor") = std::format("{} {} {}", r, g, b);
					*find_vision_key(result, "fogColorIntensity") = "1";
					*find_vision_key(result, "fogMaxOpacity") = std::format("{}", std::clamp(max_opacity, 0.0f, 1.0f));
				}
			}
		}

		void dump_net_const_strings(const std::vector<std::string>& anims)
		{
			namespace target = zonetool::iw7;

			static const char* level_tags[]
			{
				"mdl", "mat", "rmb", "rmg", "veh", "efx", "vfx", "loc", "shk", "tag", "hic", "sic",
				"nps", "mic", "wep", "hnt", "anm", "acl", "lui", "sut", "ges", "tgt", "vsn",
			};

			std::vector<const char*> anim_ptrs;
			anim_ptrs.reserve(anims.size());
			for (const auto& anim : anims)
			{
				anim_ptrs.push_back(anim.c_str());
			}

			for (auto type = 0; type <= target::NETCONSTSTRINGTYPE_VISION; type++)
			{
				const auto name = std::format("ncs_{}_level", level_tags[type]);

				target::NetConstStrings asset{};
				asset.name = name.data();
				asset.stringType = static_cast<target::NetConstStringType>(type);
				asset.sourceType = target::NETCONSTSTRINGSOURCE_MAP;
				if (type == target::NETCONSTSTRINGTYPE_ANIM && !anim_ptrs.empty())
				{
					asset.entryCount = static_cast<unsigned int>(anim_ptrs.size());
					asset.stringList = anim_ptrs.data();
				}
				target::net_const_strings::dump(&asset);
			}
		}

		void dump_empty_glass_world(const char* name)
		{
			namespace target = zonetool::iw7;

			target::G_GlassData data{};
			target::GlassWorld asset{};
			asset.name = name;
			asset.g_glassData = &data;
			target::glass_world::dump(&asset);
		}

		void dump_empty_fx_world(const char* name)
		{
			zonetool::iw7::FxWorld asset{};
			asset.name = name;
			zonetool::iw7::fx_world::dump(&asset);
		}

		void dump_script(const std::string& name, const std::string& source)
		{
			static auto context = []
			{
				auto result = std::make_unique<xsk::gsc::iw7::context>(xsk::gsc::instance::server);
				result->init(xsk::gsc::build::prod, {});
				return result;
			}();

			std::vector<std::uint8_t> data(source.begin(), source.end());
			const auto assembly = context->compiler().compile(name + ".gsc", data);
			const auto [bytecode, stack, devmap] = context->assembler().assemble(*assembly);
			const auto buffer = utils::compression::zlib::compress(std::string(reinterpret_cast<const char*>(stack.data), stack.size));

			zonetool::iw7::ScriptFile script{};
			script.name = name.data();
			script.compressedLen = static_cast<int>(buffer.size());
			script.len = static_cast<int>(stack.size);
			script.bytecodeLen = static_cast<int>(bytecode.size);
			script.buffer = buffer.data();
			script.bytecode = reinterpret_cast<char*>(const_cast<std::uint8_t*>(bytecode.data));
			zonetool::iw7::scriptfile::dump(&script);
		}

		std::string port_fx(const std::string& fx_source, const std::string& createfx_source)
		{
			std::string body;
			std::smatch match;

			const auto fx_text = strip_script_comments(fx_source);
			const std::regex load_fx(R"(level\._effect\s*\[\s*"([^"]+)\"\s*\]\s*=\s*loadfx\s*\(\s*"([^"]+)\"\s*\)\s*;)", std::regex_constants::icase);
			for (auto begin = fx_text.cbegin(); std::regex_search(begin, fx_text.cend(), match, load_fx); begin = match[0].second)
			{
				body += std::format("\n    level._effect[\"{}\"] = loadfx( \"{}\" );", match[1].str(), particle_system::asset_name(match[2].str()));
			}

			if (body.empty())
			{
				return body;
			}

			const auto createfx_text = strip_script_comments(createfx_source);
			const std::regex statement(R"(ent\s*=\s*(?:[\w\\]+::)?create(\w+)\s*\(\s*("[^"]+\")?\s*\)\s*;|ent\.v\s*\[\s*("[^"]+\")\s*\]\s*=\s*([^;]+);)", std::regex_constants::icase);
			auto is_effect = false;
			for (auto begin = createfx_text.cbegin(); std::regex_search(begin, createfx_text.cend(), match, statement); begin = match[0].second)
			{
				if (match[1].matched)
				{
					const auto kind = utils::string::to_lower(match[1].str());
					is_effect = match[2].matched && (kind == "oneshoteffect" || kind == "loopeffect");
					if (is_effect)
					{
						body += std::format("\n    ent = scripts\\engine\\utility::create{}( {} );", kind, match[2].str());
					}
				}
				else if (is_effect)
				{
					body += std::format("\n    ent.v[{}] = {};", match[3].str(), match[4].str());
				}
			}

			return body;
		}

		animated_models_port port_animated_models(const std::unordered_map<std::string, std::string>& script_sources,
			const std::unordered_set<std::string>& available_sounds)
		{
			std::map<std::string, std::string> model_anims;
			const std::regex model_re(R"re(model\s*=\s*"([^"]+)"\s*;)re", std::regex_constants::icase);
			const std::regex str_anim_re(R"re(level\.anim_prop_models\s*\[\s*model\s*\]\s*\[\s*"[^"]+"\s*\]\s*=\s*"([^"]+)"\s*;)re", std::regex_constants::icase);
			const std::regex pct_anim_re(R"re(level\.anim_prop_models\s*\[\s*model\s*\]\s*\[\s*"[^"]+"\s*\]\s*=\s*%([A-Za-z0-9_]+)\s*;)re", std::regex_constants::icase);

			for (const auto& [path, raw] : script_sources)
			{
				if (path.starts_with("maps/animated_models/") && path.ends_with(".gsc"))
				{
					const auto clean = strip_script_comments(raw);
					std::smatch model_match;
					if (!std::regex_search(clean, model_match, model_re))
					{
						continue;
					}

					std::smatch anim_match;
					if (std::regex_search(clean, anim_match, str_anim_re) || std::regex_search(clean, anim_match, pct_anim_re))
					{
						model_anims[model_match[1].str()] = anim_match[1].str();
					}
				}
				else if (path.starts_with("common_scripts/_destructible_types_anim_") && path.ends_with(".gsc"))
				{
					const auto clean = strip_script_comments(raw);
					if (clean.find("\"me_fanceil1_spin\"") != std::string::npos)
					{
						model_anims["me_fanceil1"] = "me_fanceil1_spin";
					}
					if (clean.find("\"ex_airconditioner_fan\"") != std::string::npos)
					{
						model_anims["com_ex_airconditioner"] = "ex_airconditioner_fan";
					}
				}
			}

			if (model_anims.empty())
			{
				return {};
			}

			animated_models_port result;
			std::set<std::string> unique_anims;
			result.function = "\nzt_play_animated_models()\n{\n    anims = [];";
			for (const auto& [model, anim] : model_anims)
			{
				unique_anims.insert(anim);
				result.function += std::format("\n    anims[\"{}\"] = \"{}\";", model, anim);
			}
			for (const auto& anim : unique_anims)
			{
				result.anims.push_back(anim);
				result.precache += std::format("\n    precachempanim( \"{}\" );", anim);
			}

			const auto has_ac_sound = model_anims.contains("com_ex_airconditioner")
				&& available_sounds.contains("airconditioner_running_loop");
			if (has_ac_sound)
			{
				result.precache += "\n    precachesound( \"airconditioner_running_loop\" );";
			}

			result.function += R"(
    foreach ( ent in getentarray( "script_model", "classname" ) )
    {
        if ( isdefined( ent.model ) && isdefined( anims[ent.model] ) )
            ent scriptmodelplayanim( anims[ent.model] );)";
			if (has_ac_sound)
			{
				result.function += R"(
        if ( isdefined( ent.model ) && ent.model == "com_ex_airconditioner" )
            ent playloopsound( "airconditioner_running_loop" );)";
			}
			result.function += R"(
    }
}
)";
			return result;
		}

		map_sounds_port port_map_sounds(const std::string& createfx_source,
			const std::unordered_set<std::string>& available_sounds)
		{
			map_sounds_port result;
			if (createfx_source.empty())
			{
				return result;
			}

			const auto clean = strip_script_comments(createfx_source);
			const std::regex statement(
				R"re(ent\s*=\s*(?:[\w\\]+::)?create(\w+)\s*\([^)]*\)\s*;|ent\.v\s*\[\s*"([^"]+)"\s*\]\s*=\s*([^;]+);)re",
				std::regex_constants::icase);

			struct sound_ent
			{
				std::string origin;
				std::string alias;
			};

			std::vector<sound_ent> sounds;
			sound_ent current{};
			auto in_loop_sound = false;
			const auto flush = [&]
			{
				if (in_loop_sound && !current.origin.empty() && !current.alias.empty())
				{
					result.aliases.insert(current.alias);
					sounds.push_back(current);
				}
				current = {};
				in_loop_sound = false;
			};

			std::smatch match;
			for (auto begin = clean.cbegin(); std::regex_search(begin, clean.cend(), match, statement); begin = match[0].second)
			{
				if (match[1].matched)
				{
					flush();
					const auto kind = utils::string::to_lower(match[1].str());
					in_loop_sound = (kind == "loopsound");
				}
				else if (in_loop_sound)
				{
					const auto key = utils::string::to_lower(match[2].str());
					auto val = match[3].str();
					if (key == "origin")
					{
						current.origin = val;
					}
					else if (key == "soundalias")
					{
						const auto q1 = val.find('"');
						const auto q2 = val.rfind('"');
						if (q1 != std::string::npos && q2 > q1)
						{
							current.alias = val.substr(q1 + 1, q2 - q1 - 1);
						}
					}
				}
			}
			flush();

			if (sounds.empty() || available_sounds.empty())
			{
				return result;
			}

			std::set<std::string> used_aliases;
			std::string body;
			for (const auto& snd : sounds)
			{
				const auto lower = utils::string::to_lower(snd.alias);
				if (!available_sounds.contains(lower))
				{
					continue;
				}

				used_aliases.insert(snd.alias);
				body += std::format("\n    e = spawn( \"script_origin\", {} );\n    e playloopsound( \"{}\" );",
					snd.origin, snd.alias);
			}

			if (body.empty())
			{
				return result;
			}

			for (const auto& alias : used_aliases)
			{
				result.precache += std::format("\n    precachesound( \"{}\" );", alias);
			}

			result.function = std::format("\nzt_play_map_sounds()\n{{{}\n}}\n", body);
			return result;
		}

		void dump_vision(const std::string& name, const std::string& source_text, const std::string& art_script)
		{
			auto source = parse_vision(source_text);

			vision_values result;
			for (const auto& entry : vision_schema)
			{
				result.emplace_back(entry.key, entry.value);
			}

			map_film(source, result);
			map_art_fog(art_script, result);
			for (const auto& [key, value] : source)
			{
				if (auto* target = find_vision_key(result, key.data()))
				{
					*target = value;
				}
			}

			std::string text;
			for (const auto& [key, value] : result)
			{
				text += key + " \"" + value + "\"\r\n";
			}

			filesystem::file file(name);
			file.open("wb");
			file.write(text);
			file.close();
		}
	}
}
