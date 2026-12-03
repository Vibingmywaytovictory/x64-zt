#include <std_include.hpp>
#include "converter.hpp"

#include <game.hpp>

#include <utils/io.hpp>
#include <utils/string.hpp>

namespace zonetool::iw8::converter::backport
{
	namespace
	{
		std::vector<std::string> csv_rows;
		std::filesystem::path game_folder;

		std::string row_type(const std::string& row)
		{
			return row.substr(0, row.find(','));
		}

		bool is_target_row(const std::string& row)
		{
			const auto type = row_type(row);
			return type == "techset" || type == "vertexshader" || type == "hullshader" || type == "domainshader" || type == "pixelshader";
		}
	}

	const std::filesystem::path& target_folder()
	{
		if (game_folder.empty())
		{
			throw std::runtime_error("IW8 1.20 game folder is not set");
		}

		return game_folder;
	}

	void set_target_folder(const std::filesystem::path& folder)
	{
		game_folder = folder;
	}

	void add_csv_row(const std::string_view type, const std::string_view name)
	{
		auto row = std::format("{},{}", type, name);
		if (std::ranges::find(csv_rows, row) == csv_rows.end())
		{
			csv_rows.emplace_back(std::move(row));
		}
	}

	void write_csv(const std::string& zone_name)
	{
		std::string source;
		utils::io::read_file(filesystem::get_dump_path() + zone_name + ".iw8.csv", &source);
		if (source.empty() && csv_rows.empty())
		{
			return;
		}

		std::ranges::stable_sort(csv_rows, {}, [](const std::string& row)
		{
			return row_type(row) == "techset" ? 1 : 0;
		});

		std::string text;
		auto inserted = false;
		const auto append_target_rows = [&]
		{
			for (const auto& target_row : csv_rows)
			{
				text += target_row + "\n";
			}
			inserted = true;
		};

		for (auto row : utils::string::split(source, '\n'))
		{
			if (!row.empty() && row.back() == '\r')
			{
				row.pop_back();
			}

			if (row.empty())
			{
				continue;
			}

			if (!inserted && (is_target_row(row) || row_type(row) == "material"))
			{
				append_target_rows();
			}

			if (!is_target_row(row))
			{
				text += row + "\n";
			}
		}

		if (!inserted)
		{
			append_target_rows();
		}

		filesystem::file csv(zone_name + ".csv");
		csv.open("wb");
		csv.write(text);
		csv.close();
		csv_rows.clear();
	}
}

namespace zonetool::convert::iw8_backport
{
	namespace
	{
		template <typename S>
		S* header_as(void* header)
		{
			return static_cast<S*>(header);
		}

		void dump_asset(const std::int32_t type, void* header)
		{
			namespace target = zonetool::iw8::converter::backport;

			switch (type)
			{
			case zonetool::iw8::ASSET_TYPE_MATERIAL:
				target::material::dump(header_as<zonetool::iw8::Material>(header));
				break;
			case zonetool::iw8::ASSET_TYPE_IMAGE:
				target::gfximage::dump(header_as<zonetool::iw8::GfxImage>(header));
				break;
			case zonetool::iw8::ASSET_TYPE_TECHNIQUE_SET:
			case zonetool::iw8::ASSET_TYPE_VERTEXSHADER:
			case zonetool::iw8::ASSET_TYPE_HULLSHADER:
			case zonetool::iw8::ASSET_TYPE_DOMAINSHADER:
			case zonetool::iw8::ASSET_TYPE_PIXELSHADER:
				break;
			default:
				zonetool::iw8::dump_asset(static_cast<zonetool::iw8::XAssetType>(type), header);
				break;
			}
		}

		void setup(const std::filesystem::path& target_game_path)
		{
			zonetool::iw8::converter::backport::set_target_folder(target_game_path);
			zonetool::iw8::converter::backport::techset::load_catalog();
		}

		void finish(const std::string& zone_name)
		{
			zonetool::iw8::converter::backport::techset::dump_used();
			zonetool::iw8::converter::backport::write_csv(zone_name);
		}
	}

	const converter& definition()
	{
		static const converter backport
		{
			.source = "iw8",
			.target = "iw8",
			.dump_asset = dump_asset,
			.setup = setup,
			.finish = finish,
		};

		return backport;
	}
}
