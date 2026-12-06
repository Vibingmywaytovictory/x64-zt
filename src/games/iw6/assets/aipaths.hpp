#pragma once
#include "../iw6.hpp"

namespace zonetool::iw6
{
	class path_data : public asset_interface
	{
	private:
		std::string name_;
		PathData* asset_ = nullptr;

		std::vector<std::pair<scr_string_t*, const char*>> script_strings;
		void add_script_string(scr_string_t* ptr, const char* str);
		const char* get_script_string(scr_string_t* ptr);
		void relocate_script_strings(const pathnode_t* from, std::size_t count, pathnode_t* to);

		PathData* parse_iw6(const std::string& name, zone_memory* mem, bool use_path = true);
		PathData* parse_h1(const std::string& name, zone_memory* mem, bool use_path = true);

	public:
		static bool compile(const std::string& map, const std::string& input, const std::string& output,
			const std::string& spawn_list, const std::string& ents);

		static bool selftest(const std::vector<std::string>& args);

		PathData* parse(const std::string& name, zone_memory* mem);
		void init(const std::string& name, zone_memory* mem) override;
		void prepare(zone_buffer* buf, zone_memory* mem) override;
		void load_depending(zone_base* zone) override;

		void* pointer() override { return asset_; }
		bool referenced() override { return name_.starts_with(","); }
		std::string name() override;
		std::int32_t type() override;
		static void read(zone_reader& reader, PathData* asset);
		void write(zone_base* zone, zone_buffer* buffer) override;

		static void dump(PathData* asset);
	};
}
