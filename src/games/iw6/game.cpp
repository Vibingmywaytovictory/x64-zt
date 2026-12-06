#include <std_include.hpp>

#include <game.hpp>
#include "iw6.hpp"

#include <xsk/gsc/engine/iw6_pc.hpp>

namespace zonetool::iw6
{
	void dump_zone(const std::filesystem::path& zone_folder, const std::filesystem::path& zone_path, const converter* converter);
	void dump_map(const std::filesystem::path& zone_folder, const std::string& map, const converter* converter, bool skip_common);
	void dump_asset(const std::filesystem::path& zone_folder, const std::filesystem::path& zone_path, const std::string& type,
		const std::string& name, const converter* converter);
	void verify_zone(const std::filesystem::path& zone_folder, const std::filesystem::path& zone_path);
	std::string list_zone(const std::filesystem::path& zone_folder, const std::filesystem::path& zone_path);
	void build_zone(const std::filesystem::path& zone_folder, const std::string& name);

	bool compile_paths(const std::span<const std::string> args)
	{
		if (args.empty() || args.size() == 2 || args.size() > 5)
		{
			ZONETOOL_ERROR("usage: compilepaths <map> [<input without extension> <output.iw6aipaths> [<spawnList.json> [<map.ents>]]]");
			return false;
		}

		const auto& map = args[0];
		if (args.size() == 1)
		{
			const auto input = "zonetool\\" + map + "_path\\maps\\mp\\" + map + ".d3dbsp";
			const auto ents = "zonetool\\" + map + "\\maps\\mp\\" + map + ".d3dbsp.ents";
			return path_data::compile(map, input, input + ".iw6aipaths", ents + ".spawnList.json", ents);
		}

		return path_data::compile(map, args[1], args[2], args.size() > 3 ? args[3] : "", args.size() > 4 ? args[4] : "");
	}

	std::optional<bool> run_command(const std::string& name, const std::span<const std::string> args)
	{
		if (name == "compilepaths")
		{
			return compile_paths(args);
		}

		if (name == "pathselftest")
		{
			return path_data::selftest({args.begin(), args.end()});
		}

		return {};
	}

	std::string token_name(const std::uint32_t id)
	{
		static const xsk::gsc::iw6_pc::context context{xsk::gsc::instance::server};
		return context.token_name(id);
	}

	const game& definition()
	{
		static constexpr std::array<std::string_view, 2> binaries{"iw6mp64_ship.exe", "iw6sp64_ship.exe"};
		static const game iw6
		{
			.name = "iw6",
			.display_name = "Call of Duty: Ghosts",
			.steam_folder = "Call of Duty Ghosts",
			.binaries = binaries,
			.format =
			{
				.container = xfile::container::s1,
				.unsigned_magic = "IWffu100",
				.signed_magic = "IWff0100",
				.version = 565,
				.block_count = 7,
				.auth_block_size = 0x2000,
				.auth_blocks_per_group = 256,
			},
			.dump_zone = dump_zone,
			.dump_map = dump_map,
			.dump_asset = dump_asset,
			.verify_zone = verify_zone,
			.list_zone = list_zone,
			.build_zone = build_zone,
			.token_name = token_name,
			.run_command = run_command,
		};

		return iw6;
	}
}
