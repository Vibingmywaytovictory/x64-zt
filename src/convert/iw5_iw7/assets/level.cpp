#include <std_include.hpp>

#include "../include.hpp"
#include "level.hpp"
#include "particle_system.hpp"

#include <iw7/common/level_builder.hpp>

#include <utils/string.hpp>

#include <map>
#include <set>
#include <unordered_set>

namespace zonetool::iw5::converter::iw7
{
	namespace level
	{
		using zonetool::iw7::level_builder::strip_script_comments;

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
	}
}
