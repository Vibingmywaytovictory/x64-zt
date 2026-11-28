#include <std_include.hpp>

#include "../include.hpp"
#include "scriptfile.hpp"

#include <iw9/assets/scriptfile.hpp>

#include <utils/compression.hpp>
#include <utils/string.hpp>

#include <xsk/gsc/engine/iw8.hpp>
#include <xsk/gsc/engine/iw9.hpp>

namespace zonetool::iw8::converter::iw9::scriptfile
{
	namespace
	{
		xsk::gsc::iw8::context& source_context()
		{
			static auto context = []
			{
				auto result = std::make_unique<xsk::gsc::iw8::context>(xsk::gsc::instance::server);
				result->init(xsk::gsc::build::prod, {});
				return result;
			}();
			return *context;
		}

		xsk::gsc::iw9::context& target_context()
		{
			static auto context = []
			{
				auto result = std::make_unique<xsk::gsc::iw9::context>(xsk::gsc::instance::server);
				result->init(xsk::gsc::build::prod, {});
				return result;
			}();
			return *context;
		}

		const std::unordered_map<std::string_view, std::string_view>& builtin_renames()
		{
			static const std::unordered_map<std::string_view, std::string_view> renames{};
			return renames;
		}

		struct script_names
		{
			std::set<std::string> missing_builtins;
			std::set<std::string> missing_paths;
			std::set<std::string> missing_functions;
			std::set<std::string> dvar_builtins;
			std::set<std::string> unnamed;

			bool empty() const
			{
				return this->missing_builtins.empty() && this->missing_paths.empty() && this->missing_functions.empty() && this->dvar_builtins.empty() && this->unnamed.empty();
			}
		};

		bool is_identifier_char(const char c)
		{
			return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
		}

		bool is_unnamed(const std::string_view name)
		{
			return name.starts_with("_id_") || name.starts_with("_func_") || name.starts_with("_meth_");
		}

		std::string translate(const std::string_view source, script_names& names)
		{
			auto& iw8 = source_context();
			auto& iw9 = target_context();

			std::string result;
			result.reserve(source.size());

			for (std::size_t pos = 0; pos < source.size();)
			{
				const auto c = source[pos];
				if (c == '"')
				{
					const auto start = pos++;
					while (pos < source.size() && source[pos] != '"')
					{
						pos += source[pos] == '\\' ? 2 : 1;
					}
					pos++;
					result.append(source.substr(start, pos - start));
					continue;
				}

				if (c == '/' && pos + 1 < source.size() && source[pos + 1] == '/')
				{
					const auto end = source.find('\n', pos);
					const auto length = (end == std::string_view::npos ? source.size() : end) - pos;
					result.append(source.substr(pos, length));
					pos += length;
					continue;
				}

				if (!is_identifier_char(c))
				{
					result.push_back(c);
					pos++;
					continue;
				}

				const auto start = pos;
				while (pos < source.size() && (is_identifier_char(source[pos]) || source[pos] == '\\'))
				{
					pos++;
				}

				std::string word{source.substr(start, pos - start)};
				if (is_unnamed(word))
				{
					names.unnamed.insert(word);
				}

				if (source.substr(pos, 2) == "::")
				{
					auto path = word;
					std::replace(path.begin(), path.end(), '\\', '/');
					if (!path.empty() && !is_unnamed(path) && iw9.path_name(iw9.path_id(path + ".gsc")).starts_with("_id_"))
					{
						names.missing_paths.insert(word);
					}

					result.append(word);
					continue;
				}

				auto next = pos;
				while (next < source.size() && (source[next] == ' ' || source[next] == '\t'))
				{
					next++;
				}

				const auto far_call = start >= 2 && source.substr(start - 2, 2) == "::";
				const auto call = next < source.size() && source[next] == '(';
				if (far_call && !is_unnamed(word) && iw9.hash_name(iw9.hash_id(word)).starts_with("_id_"))
				{
					names.missing_functions.insert(word);
				}

				if (call && !far_call && (iw8.func_exists(word) || iw8.meth_exists(word)))
				{
					if (utils::string::to_lower(word).contains("dvar"))
					{
						names.dvar_builtins.insert(word);
					}

					if (const auto rename = builtin_renames().find(word); rename != builtin_renames().end())
					{
						word = rename->second;
					}

					if (is_unnamed(word) || !(iw9.func_exists(word) || iw9.meth_exists(word)))
					{
						names.missing_builtins.insert(word);
					}
				}

				result.append(word);
			}

			return result;
		}

		std::string decompile(const ScriptFile* asset)
		{
			const std::string compressed_stack{asset->buffer, static_cast<std::uint32_t>(asset->compressedLen)};
			const auto decompressed_stack = utils::compression::zlib::decompress(compressed_stack);

			const std::vector<std::uint8_t> stack{decompressed_stack.begin(), decompressed_stack.end()};
			const std::vector<std::uint8_t> bytecode{asset->bytecode, asset->bytecode + asset->bytecodeLen};

			auto& context = source_context();
			const auto assembly = context.disassembler().disassemble(bytecode, stack);
			const auto program = context.decompiler().decompile(*assembly);
			const auto source = context.printer().print(*program);
			return {source.begin(), source.end()};
		}

		std::string join(const std::set<std::string>& names)
		{
			std::string result;
			for (const auto& name : names)
			{
				result += result.empty() ? name : ", " + name;
			}
			return result;
		}

		void write_source(const std::string& name, const std::string& source)
		{
			filesystem::file file(name);
			file.open("wb");
			file.write(source.data(), source.size());
			file.close();
		}

		std::string map_script_name(const std::string& map)
		{
			return std::format("scripts/mp/maps/{}/{}.gsc", map, map);
		}

		std::set<std::string> converted_scripts;
		bool map_script_missing = false;

		std::string make_map_script(const std::string& map)
		{
			std::string level_scripts;
			for (const auto& script : {"gen/{0}_art", "gen/{0}_fx", "gen/{0}_sound"}) // TODO: <map>_precache needs the IW9 infil scripts in the zone
			{
				const auto path = std::format("scripts/mp/maps/{0}/", map) + std::vformat(script, std::make_format_args(map));
				if (converted_scripts.contains(path + ".gsc"))
				{
					auto call = path;
					std::replace(call.begin(), call.end(), '/', '\\');
					level_scripts += std::format("    {}::main();\n", call);
				}
			}

			return std::format(R"(main()
{{
{0}    scripts\mp\load::main();
    level.outofboundstriggers = getentarray( "OutOfBounds", "targetname" );
    level.kill_border_triggers = getentarray( "kill_border_trigger", "targetname" );
    scripts\mp\compass::setupminimap( "compass_map_{1}" );
    game["attackers"] = "allies";
    game["defenders"] = "axis";
    game["allies_outfit"] = "urban";
    game["axis_outfit"] = "woodland";
}}
)", level_scripts, map);
		}

		void compile(const std::string& name, const std::string& source)
		{
			std::vector<std::uint8_t> data(source.begin(), source.end());

			auto& context = target_context();
			const auto assembly = context.compiler().compile(name, data);
			const auto [bytecode, stack, devmap] = context.assembler().assemble(*assembly);
			const auto buffer = utils::compression::zlib::compress(std::string(reinterpret_cast<const char*>(stack.data), stack.size));

			zonetool::iw9::ScriptFile script{};
			script.name = zonetool::iw9::xhash_named(name);
			script.compressedLen = static_cast<int>(buffer.size());
			script.len = static_cast<int>(stack.size);
			script.bytecodeLen = static_cast<int>(bytecode.size);
			script.buffer = buffer.data();
			script.bytecode = reinterpret_cast<char*>(const_cast<std::uint8_t*>(bytecode.data));
			zonetool::iw9::scriptfile::dump(&script);
			add_csv_row("scriptfile", name);
		}

		bool convert(const ScriptFile* asset, const std::string& name)
		{
			try
			{
				const auto source = decompile(asset);
				write_source(name + ".iw8", source);

				script_names names;
				const auto translated = translate(source, names);
				if (!names.empty())
				{
					ZONETOOL_WARNING("scriptfile \"%s\" is not converted: %zu unnamed ids, builtins without an IW9 name (%s), paths without an IW9 script (%s), functions without an IW9 name (%s), dvar builtins (%s)",
						name.data(), names.unnamed.size(), join(names.missing_builtins).data(), join(names.missing_paths).data(), join(names.missing_functions).data(), join(names.dvar_builtins).data());
					return false;
				}

				write_source(name, translated);
				compile(name, translated);
				return true;
			}
			catch (const std::exception& e)
			{
				ZONETOOL_WARNING("scriptfile \"%s\" is not converted: %s", name.data(), e.what());
				return false;
			}
		}
	}

	void dump(ScriptFile* asset)
	{
		const std::string source_name = asset->name;
		const auto name = source_name.ends_with(".gsc") ? source_name : source_name + ".gsc";
		if (convert(asset, name))
		{
			converted_scripts.insert(name);
			return;
		}

		if (name == map_script_name(filesystem::get_fastfile()))
		{
			map_script_missing = true;
		}
	}

	void dump_generated_map_script()
	{
		if (map_script_missing)
		{
			const auto& map = filesystem::get_fastfile();
			const auto name = map_script_name(map);
			ZONETOOL_WARNING("scriptfile \"%s\" is replaced with a generated map script", name.data());
			compile(name, make_map_script(map));
		}

		converted_scripts.clear();
		map_script_missing = false;
	}
}
