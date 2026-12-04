#pragma once
#include "../include.hpp"

#include <set>
#include <unordered_set>

namespace zonetool::iw5::converter::iw7
{
	namespace level
	{
		struct animated_models_port
		{
			std::vector<std::string> anims;
			std::string precache;
			std::string function;
		};

		struct map_sounds_port
		{
			std::set<std::string> aliases;
			std::string precache;
			std::string function;
		};

		void dump_net_const_strings(const std::vector<std::string>& anims = {});
		void dump_empty_glass_world(const char* name);
		void dump_empty_fx_world(const char* name);
		void dump_script(const std::string& name, const std::string& source);
		std::string port_fx(const std::string& fx_source, const std::string& createfx_source);
		animated_models_port port_animated_models(const std::unordered_map<std::string, std::string>& script_sources,
			const std::unordered_set<std::string>& available_sounds = {});
		map_sounds_port port_map_sounds(const std::string& createfx_source,
			const std::unordered_set<std::string>& available_sounds = {});
		void dump_vision(const std::string& name, const std::string& source_text, const std::string& art_script = {});
	}
}
