#include <std_include.hpp>
#include "aipaths.hpp"
#include "cm_trace.hpp"
#include "path_strategy.hpp"

#include <utils/io.hpp>

#include <atomic>
#include <chrono>
#include <map>
#include <numbers>
#include <thread>

// 2026-10-08. -pathselftest: the regression check of the collision tracer (cm_trace.hpp)
// against IW's own path data, run before the tracer computes anything a port ships.
//
//   zonetool.exe -pathselftest                        every stock map with a dumped colmap and
//                                                     native _path dump under dump\ (below)
//   zonetool.exe -pathselftest mp_dome_ns mp_mw3_dome  named maps: dump\<map> + dump\<map>_path,
//                                                     else a port's staging, zonetool\<map> +
//                                                     zonetool\<map>_path (.iw6aipaths, else
//                                                     the H1 .aipaths with MW3's re-indexed vis)
//   zonetool.exe -pathselftest <map> <file.colmap> <paths without extension>
//   also a console command (pathselftest ...). Exit code 1 when a map misses a target.
//   options: out=<file.json> all numbers; examples=<n> (8) mismatches per kind in the JSON;
//            nodes (per-node sky results in the JSON); calibration: eye=<units> (64) sight
//            height above the node, mask=<contents> (0x1001), submodels (also trace brush
//            entities), skyeye=<units> (eye) sky ray start, skytilt=<degrees> (45) the cone rule,
//            crouch=<units> / prone=<units> (path_strategy's) exposure blocks 1 / 2 ray start
//
// 2026-10-08 (S4): it also runs the strategy layer's traced parts (path_strategy.hpp) on the
// map's own nodes and compares them with its own data: the exposure records recomputed from
// its pathVis and no-peek rows (stand: the engine's no-peek rule, a code check - target 99.5%;
// crouch / prone traced - targets 97% / 96%; block 3 from its traffic bytes), the no-peek rows
// traced bit for bit (zone-node bits and the self bit included) and the exposure that gives,
// and its zones' indoor share (0x14037EEC0) with traced sky bits against its own -
// level.outside_zones. On the 7 stock maps, 20-60 ms each: stand 99.95-100%, crouch
// 98.34-99.89%, prone 97.25-99.94% exact; traced rows have IW's row index byte for byte and
// its bits on 99.49-100%, and give stand 99.25-100%; the vertical sky ray finds 86-100% of
// its outdoor zones and adds 0-5.
//
// Per map it traces every regular node pair between eye points (mask 0x1001, world collision)
// and compares with pathVis, and one upward ray per node (mask 0x801, sky = nothing hit or
// CONTENTS_SKY first) with the sky bits after the exposure records. Targets: 99.5% of the
// pairs without a corner node (COVER_LEFT / COVER_RIGHT: IW traced those from a peek position,
// not the origin) and 88% of the sky bits. Informational: corner pairs, linked pairs, the zone
// nodes' rows, the no-peek rows, the sky with a 45-degree cone of rays, what the tracer hit on
// each kind of mismatch, a floor probe (should land on the node) and the headroom of nodes
// flagged no-stand (spawnflags 4) against the rest.
//
// 7 stock maps (chasm, dome_ns, favela_iw6, frag, prisonbreak, strikezone, warhawk), 822-1902
// regular nodes, 0.1-0.3 s each on 16 threads: non-corner pairs 99.63-99.99%, linked pairs
// 99.79-100%, no-peek rows 99.49-100%, zone rows 98.96-99.96%, corner pairs 95.5-98.3%; sky
// 84.88% (chasm, the one miss) to 96.70%, 87.6-99.0% with the cone. The 29 ports against MW3's
// own (re-indexed) pathVis: 98.57-100%, below 99.5% on park, morningwood and plaza2. Most
// misses there and on the stock maps are pairs the tracer sees through and the stored
// data has as blocked; static models are the likely blocker (not traced), but their bounds
// cross random node pairs as often, so the selftest cannot show it.

namespace zonetool::iw6
{
	namespace
	{
		constexpr double kEyeHeight = 64.0;
		constexpr double kVisTarget = 99.5;
		constexpr double kSkyTarget = 88.0;
		constexpr double kSkyRay = 65536.0;
		// the comparison rule: 4 more rays this far from vertical, any one reaching the sky.
		// Over the 7 stock maps it agrees with IW's bits on 87.6-99.0% (mean 92.3%) against
		// 84.9-96.7% (mean 91.1%) for the vertical ray alone; 30-60 degrees, 2-8 extra rays
		// and any yaw all land within 0.3 points of that (scratchpad r14\S2 sky sweep).
		constexpr double kSkyConeTilt = 45.0;
		// the floor probe starts this far above the node and looks this far down
		constexpr double kFloorProbeStart = 32.0;
		constexpr double kFloorProbeDrop = 160.0;
		// headroom probe: from just above the node, up to this
		constexpr double kHeadroomRay = 128.0;
		// a standing player needs about this much (Ghosts' stand height is 70)
		constexpr double kStandHeight = 70.0;
		constexpr std::size_t kExamples = 8;
		// stand exposure recomputed from the map's own pathVis and no-peek rows (a code check),
		// crouch / prone traced at path_strategy's heights (measured 98.34-99.89% / 97.25-99.94%)
		constexpr double kStandExposureTarget = 99.5;
		constexpr double kCrouchExposureTarget = 97.0;
		constexpr double kProneExposureTarget = 96.0;

		struct confusion
		{
			std::uint64_t both{};         // stored visible / sky, traced too
			std::uint64_t stored_only{};
			std::uint64_t traced_only{};
			std::uint64_t neither{};

			void add(const bool stored, const bool traced)
			{
				if (stored)
				{
					(traced ? this->both : this->stored_only)++;
				}
				else
				{
					(traced ? this->traced_only : this->neither)++;
				}
			}

			void add(const confusion& other)
			{
				this->both += other.both;
				this->stored_only += other.stored_only;
				this->traced_only += other.traced_only;
				this->neither += other.neither;
			}

			std::uint64_t total() const
			{
				return this->both + this->stored_only + this->traced_only + this->neither;
			}

			double agreement() const
			{
				const auto n = this->total();
				return n ? 100.0 * static_cast<double>(this->both + this->neither) / static_cast<double>(n) : 0.0;
			}

			std::string text() const
			{
				if (!this->total())
				{
					return "none";
				}
				return utils::string::va("%.2f%% of %llu (both %llu, stored only %llu, traced only %llu, neither %llu)",
					this->agreement(), this->total(), this->both, this->stored_only, this->traced_only, this->neither);
			}

			json to_json() const
			{
				return {
					{"agreement", this->agreement()}, {"total", this->total()}, {"both", this->both},
					{"stored_only", this->stored_only}, {"traced_only", this->traced_only}, {"neither", this->neither},
				};
			}
		};

		struct mismatch
		{
			std::uint32_t a;
			std::uint32_t b;
			bool stored;
		};

		struct map_case
		{
			std::string map;
			std::string colmap;   // file
			std::string paths;    // without extension
		};

		bool bit(const unsigned char* data, const std::uint64_t index)
		{
			return (data[index >> 3] >> (index & 7)) & 1;
		}

		std::uint64_t triangle_bits(const std::uint64_t n)
		{
			return n < 2 ? 0 : n * (n - 1) / 2;
		}

		bool vis_bit(const unsigned char* vis, std::uint64_t i, std::uint64_t j)
		{
			if (i < j)
			{
				std::swap(i, j);
			}
			return bit(vis, triangle_bits(i) + j);
		}

		bool is_corner(const std::uint16_t type)
		{
			return type == NODE_COVER_LEFT || type == NODE_COVER_RIGHT || type == NODE_COVER_LEFT_3D || type == NODE_COVER_RIGHT_3D;
		}

		cm_trace::vec3 above(const pathnode_t& node, const double height)
		{
			const auto& o = node.constant.vLocalOrigin;
			return {o[0], o[1], o[2] + height};
		}

		double elapsed_ms(const std::chrono::steady_clock::time_point& since)
		{
			return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
		}

		unsigned int worker_count()
		{
			const auto n = std::thread::hardware_concurrency();
			return std::clamp(n, 1u, 32u);
		}

		// body(item, worker) for item in [0, count), items handed out in order
		template <typename Body>
		void parallel_for(const std::size_t count, const unsigned int workers, Body&& body)
		{
			std::atomic<std::size_t> next{0};
			std::vector<std::thread> pool;
			for (auto w = 0u; w < workers; w++)
			{
				pool.emplace_back([&, w]()
				{
					for (;;)
					{
						const auto item = next.fetch_add(1);
						if (item >= count)
						{
							break;
						}
						body(item, w);
					}
				});
			}
			for (auto& thread : pool)
			{
				thread.join();
			}
		}

		double median(std::vector<double> values)
		{
			if (values.empty())
			{
				return 0.0;
			}
			const auto mid = values.size() / 2;
			std::nth_element(values.begin(), values.begin() + mid, values.end());
			return values[mid];
		}

		// "<material> (contents 0x.., brush|triangle)", or what an unblocked ray means
		std::string blocker_name(const cm_trace::world& world, const cm_trace::trace_result& hit)
		{
			if (!hit.hit)
			{
				return "nothing";
			}
			return utils::string::va("%s (contents 0x%X, %s%s%s)", *world.material_name(hit.material) ? world.material_name(hit.material) : "?",
				hit.contents, hit.kind == cm_trace::primitive::brush ? "brush" : "triangle",
				hit.model > 0 ? utils::string::va(" of submodel %d", hit.model) : "", hit.start_solid ? ", start inside" : "");
		}

		std::vector<std::pair<std::string, std::uint64_t>> top_counts(const std::map<std::string, std::uint64_t>& counts, const std::size_t count)
		{
			std::vector<std::pair<std::string, std::uint64_t>> sorted(counts.begin(), counts.end());
			std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
			if (sorted.size() > count)
			{
				sorted.resize(count);
			}
			return sorted;
		}

		json counts_json(const std::map<std::string, std::uint64_t>& counts)
		{
			auto out = json::array();
			for (const auto& [name, count] : top_counts(counts, 32))
			{
				out.push_back({{"what", name}, {"count", count}});
			}
			return out;
		}

		std::string with_slashes(std::string path)
		{
			std::replace(path.begin(), path.end(), '/', '\\');
			return path;
		}

		bool file_exists(const std::string& path)
		{
			std::error_code ec;
			return std::filesystem::is_regular_file(path, ec);
		}

		// dump\<map> + dump\<map>_path (a stock map), else zonetool\<map> + zonetool\<map>_path (a port)
		std::optional<map_case> find_case(const std::string& map)
		{
			for (const auto* root : {"dump", "zonetool"})
			{
				const std::string colmap = utils::string::va("%s\\%s\\maps\\mp\\%s.d3dbsp.colmap", root, map.data(), map.data());
				const std::string paths = utils::string::va("%s\\%s_path\\maps\\mp\\%s.d3dbsp", root, map.data(), map.data());
				if (file_exists(colmap) && (file_exists(paths + ".iw6aipaths") || file_exists(paths + ".aipaths")))
				{
					return map_case{map, colmap, paths};
				}
			}
			return {};
		}

		std::vector<map_case> stock_cases()
		{
			std::vector<map_case> cases;
			std::error_code ec;
			for (const auto& entry : std::filesystem::directory_iterator("dump", ec))
			{
				if (!entry.is_directory())
				{
					continue;
				}
				const auto map = entry.path().filename().string();
				const std::string colmap = utils::string::va("dump\\%s\\maps\\mp\\%s.d3dbsp.colmap", map.data(), map.data());
				const std::string paths = utils::string::va("dump\\%s_path\\maps\\mp\\%s.d3dbsp", map.data(), map.data());
				if (file_exists(colmap) && file_exists(paths + ".iw6aipaths"))
				{
					cases.push_back({map, colmap, paths});
				}
			}
			std::sort(cases.begin(), cases.end(), [](const map_case& a, const map_case& b) { return a.map < b.map; });
			return cases;
		}
	}

	bool path_data::selftest(const std::vector<std::string>& args)
	{
		auto eye = kEyeHeight;
		std::optional<double> sky_eye;
		auto example_count = kExamples;
		auto submodels = false;        // also trace the brush entities (IW's path data leaves them out)
		auto sight_mask = cm_trace::mask_sight;
		auto sky_tilt = kSkyConeTilt;  // the informational cone rule's tilt
		auto node_detail = false;      // per-node sky results in the JSON
		path_strategy::trace_settings strategy{};   // the compile's heights; eye / skyeye follow eye=
		std::optional<double> crouch, prone;
		std::string out;
		std::vector<std::string> names;

		for (const auto& arg : args)
		{
			if (arg.starts_with("out="))
			{
				out = arg.substr(4);
			}
			else if (arg.starts_with("crouch="))
			{
				crouch = std::atof(arg.data() + 7);
			}
			else if (arg.starts_with("prone="))
			{
				prone = std::atof(arg.data() + 6);
			}
			else if (arg.starts_with("eye="))
			{
				eye = std::atof(arg.data() + 4);
			}
			else if (arg.starts_with("skyeye="))
			{
				sky_eye = std::atof(arg.data() + 7);
			}
			else if (arg.starts_with("mask="))
			{
				sight_mask = static_cast<int>(std::strtoul(arg.data() + 5, nullptr, 0));
			}
			else if (arg.starts_with("skytilt="))
			{
				sky_tilt = std::atof(arg.data() + 8);
			}
			else if (arg == "nodes")
			{
				node_detail = true;
			}
			else if (arg == "submodels")
			{
				submodels = true;
			}
			else if (arg.starts_with("examples="))
			{
				example_count = static_cast<std::size_t>(std::max(0, std::atoi(arg.data() + 9)));
			}
			else
			{
				names.push_back(arg);
			}
		}

		std::vector<map_case> cases;
		if (names.size() == 3 && names[1].ends_with(".colmap"))
		{
			cases.push_back({names[0], with_slashes(names[1]), with_slashes(names[2])});
		}
		else if (names.empty())
		{
			cases = stock_cases();
			if (cases.empty())
			{
				ZONETOOL_ERROR("pathselftest: no dump\\<map>\\maps\\mp\\<map>.d3dbsp.colmap with a dump\\<map>_path .iw6aipaths");
				return false;
			}
		}
		else
		{
			for (const auto& name : names)
			{
				const auto found = find_case(name);
				if (!found)
				{
					ZONETOOL_ERROR("pathselftest %s: no colmap and path data under dump\\ or zonetool\\", name.data());
					return false;
				}
				cases.push_back(*found);
			}
		}

		const auto workers = worker_count();
		const auto sky_height = sky_eye.value_or(eye);
		strategy.eye = eye;
		strategy.sky = sky_height;
		strategy.crouch = crouch.value_or(strategy.crouch);
		strategy.prone = prone.value_or(strategy.prone);

		ZONETOOL_INFO("pathselftest: %zu map(s), sight at +%.0f mask 0x%X, sky rays from +%.0f (vertical, and a %.0f-degree cone for comparison), %u threads",
			cases.size(), eye, sight_mask, sky_height, sky_tilt, workers);

		auto all_pass = true;
		auto report = json::array();
		std::vector<std::string> summary;

		for (const auto& c : cases)
		{
			const auto map_started = std::chrono::steady_clock::now();
			json entry = {
				{"map", c.map}, {"colmap", c.colmap}, {"paths", c.paths}, {"eye", eye}, {"sight_mask", sight_mask},
				{"sky_eye", sky_height}, {"sky_mask", cm_trace::mask_sky}, {"sky_cone_tilt", sky_tilt},
			};

			// collision
			std::string error;
			const auto load_started = std::chrono::steady_clock::now();
			const auto world = cm_trace::world::load(c.colmap, &error, submodels);
			if (!world)
			{
				ZONETOOL_ERROR("pathselftest %s: %s", c.map.data(), error.data());
				all_pass = false;
				summary.push_back(utils::string::va("%-20s FAIL (no collision: %s)", c.map.data(), error.data()));
				continue;
			}
			const auto load_ms = elapsed_ms(load_started);
			const auto& wi = world->info();


			ZONETOOL_INFO("pathselftest %s: traced %u of %u brushes (%u side planes, %u box-only, %u with bad sides) and %u of %u terrain triangles; %s %u submodels (%u brushes, %u triangles); not traced: %u unreached brushes, %u triangles in no leaf, %u static models",
				c.map.data(), wi.brushes, wi.brushes_in_colmap, wi.brush_planes, wi.brushes_without_sides, wi.brushes_bad_sides, wi.triangles,
				wi.triangles_in_colmap, submodels ? "with" : "without", wi.submodels, wi.brushes_submodel, wi.triangles_submodel,
				wi.brushes_unreached, wi.triangles_skipped, wi.static_models);
			ZONETOOL_INFO("pathselftest %s:   hierarchy %u nodes, depth %u; read + built in %.0f ms (hierarchy and ownership %.0f ms)",
				c.map.data(), wi.bvh_nodes, wi.bvh_depth, load_ms, wi.build_ms);

			entry["world"] = {
				{"materials", wi.materials}, {"brushes", wi.brushes}, {"brushes_in_colmap", wi.brushes_in_colmap},
				{"brushes_submodel", wi.brushes_submodel}, {"brushes_unreached", wi.brushes_unreached}, {"brush_planes", wi.brush_planes},
				{"brushes_without_sides", wi.brushes_without_sides}, {"brushes_bad_sides", wi.brushes_bad_sides}, {"triangles", wi.triangles},
				{"triangles_in_colmap", wi.triangles_in_colmap}, {"triangles_submodel", wi.triangles_submodel},
				{"triangles_skipped", wi.triangles_skipped}, {"submodels", wi.submodels}, {"submodels_traced", submodels},
				{"static_models", wi.static_models}, {"bvh_nodes", wi.bvh_nodes}, {"bvh_depth", wi.bvh_depth},
				{"load_ms", load_ms}, {"build_ms", wi.build_ms},
			};

			// path data
			zone_memory mem(256ull * 1024ull * 1024ull);
			path_data parser;
			PathData* paths = nullptr;
			auto format = "iw6aipaths";
			try
			{
				paths = parser.parse_iw6(c.paths, &mem, false);
				if (!paths)
				{
					paths = parser.parse_h1(c.paths, &mem, false);
					format = "aipaths (H1, MW3's vis re-indexed)";
				}
			}
			catch (const std::exception& ex)
			{
				ZONETOOL_ERROR("pathselftest %s: %s: %s", c.map.data(), c.paths.data(), ex.what());
			}
			if (!paths || !paths->nodes)
			{
				ZONETOOL_ERROR("pathselftest %s: cannot read %s(.iw6aipaths|.aipaths)", c.map.data(), c.paths.data());
				all_pass = false;
				summary.push_back(utils::string::va("%-20s FAIL (no path data)", c.map.data()));
				continue;
			}

			const std::uint64_t n = paths->nodeCount;
			const std::uint64_t zones = paths->zoneCount > 0 && static_cast<std::uint64_t>(paths->zoneCount) <= n ? paths->zoneCount : 0;
			const auto r = n - zones;
			const auto* nodes = paths->nodes;

			std::vector<bool> corner(r);
			std::uint64_t corner_nodes = 0;
			for (auto i = 0ull; i < r; i++)
			{
				corner[i] = is_corner(nodes[i].constant.type);
				corner_nodes += corner[i];
			}
			entry["nodes"] = {{"total", n}, {"zones", zones}, {"regular", r}, {"corner", corner_nodes}, {"format", format}};

			auto map_pass = true;
			std::string vis_text = "no pathVis";
			std::string sky_text = "no sky bits";

			// node-to-node sight against pathVis, every regular pair
			std::vector<std::uint8_t> traced(triangle_bits(r), 0);
			const auto vis_ok = paths->pathVis && r >= 2 &&
				static_cast<std::uint64_t>(paths->visBytes) * 8 >= triangle_bits(r);
			if (vis_ok)
			{
				const auto vis_started = std::chrono::steady_clock::now();
				std::vector<confusion> plain(workers), corners(workers);
				std::vector<std::vector<mismatch>> examples(workers);

				// longest rows first
				parallel_for(r - 1, workers, [&](const std::size_t item, const unsigned int w)
				{
					const auto i = r - 1 - item;
					const auto row = triangle_bits(i);
					const auto from = above(nodes[i], eye);
					for (auto j = 0ull; j < i; j++)
					{
						const auto seen = world->sight(from, above(nodes[j], eye), sight_mask);
						traced[row + j] = seen;
						const auto stored = bit(paths->pathVis, row + j);
						if (corner[i] || corner[j])
						{
							corners[w].add(stored, seen);
						}
						else
						{
							plain[w].add(stored, seen);
							if (stored != seen)
							{
								examples[w].push_back({static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(j), stored});
							}
						}
					}
				});
				const auto vis_ms = elapsed_ms(vis_started);

				confusion plain_all{}, corner_all{};
				for (auto w = 0u; w < workers; w++)
				{
					plain_all.add(plain[w]);
					corner_all.add(corners[w]);
				}

				// linked pairs, each unordered pair once
				confusion linked{};
				for (auto i = 0ull; i < r; i++)
				{
					const auto& node = nodes[i].constant;
					for (auto k = 0u; node.Links && k < node.totalLinkCount; k++)
					{
						const std::uint64_t j = node.Links[k].nodeNum;
						if (j >= r || j == i)
						{
							continue;
						}
						auto reverse = false;
						const auto& other = nodes[j].constant;
						for (auto m = 0u; other.Links && m < other.totalLinkCount; m++)
						{
							reverse |= other.Links[m].nodeNum == i;
						}
						if (reverse && j > i)
						{
							continue; // counted from j
						}
						const auto a = std::max(i, j);
						const auto b = std::min(i, j);
						linked.add(bit(paths->pathVis, triangle_bits(a) + b), traced[triangle_bits(a) + b] != 0);
					}
				}

				// every plain mismatch, in a fixed order; what the tracer hits on the pairs IW saw
				// through says which collision IW's own sight test left out
				std::vector<mismatch> all_mismatches;
				for (const auto& list : examples)
				{
					all_mismatches.insert(all_mismatches.end(), list.begin(), list.end());
				}
				std::sort(all_mismatches.begin(), all_mismatches.end(), [](const mismatch& x, const mismatch& y)
				{
					return x.a != y.a ? x.a < y.a : x.b < y.b;
				});

				std::vector<cm_trace::trace_result> hits(all_mismatches.size());
				parallel_for(all_mismatches.size(), workers, [&](const std::size_t k, const unsigned int)
				{
					if (all_mismatches[k].stored)
					{
						hits[k] = world->first_hit(above(nodes[all_mismatches[k].a], eye), above(nodes[all_mismatches[k].b], eye), sight_mask);
					}
				});

				std::map<std::string, std::uint64_t> blockers;
				auto mismatches = json::array();
				std::size_t written[2]{};
				for (auto k = 0u; k < all_mismatches.size(); k++)
				{
					const auto& m = all_mismatches[k];
					if (m.stored)
					{
						blockers[blocker_name(*world, hits[k])]++;
					}
					if (written[m.stored] >= example_count)
					{
						continue;
					}
					written[m.stored]++;

					const auto from = above(nodes[m.a], eye);
					const auto to = above(nodes[m.b], eye);
					json item = {
						{"a", m.a}, {"b", m.b}, {"stored", m.stored},
						{"a_origin", {from[0], from[1], from[2] - eye}}, {"b_origin", {to[0], to[1], to[2] - eye}},
						{"distance", std::sqrt((to[0] - from[0]) * (to[0] - from[0]) + (to[1] - from[1]) * (to[1] - from[1]) + (to[2] - from[2]) * (to[2] - from[2]))},
					};
					if (m.stored)
					{
						const auto& hit = hits[k];
						item["blocked_by"] = {
							{"kind", hit.kind == cm_trace::primitive::brush ? "brush" : "triangle"}, {"index", hit.index},
							{"contents", hit.contents}, {"surface_flags", hit.surface_flags}, {"material", world->material_name(hit.material)},
							{"fraction", hit.fraction}, {"position", {hit.position[0], hit.position[1], hit.position[2]}},
							{"start_solid", hit.start_solid},
						};
					}
					mismatches.push_back(item);
				}

				const auto pairs = triangle_bits(r);
				const auto plain_pass = plain_all.agreement() >= kVisTarget;
				map_pass &= plain_pass;
				vis_text = utils::string::va("%.2f%%", plain_all.agreement());

				ZONETOOL_INFO("pathselftest %s: sight at +%.0f, mask 0x%X, %llu regular nodes (%llu corner): pairs without a corner node %s [%s, target %.1f%%]",
					c.map.data(), eye, sight_mask, r, corner_nodes, plain_all.text().data(), plain_pass ? "pass" : "FAIL", kVisTarget);
				ZONETOOL_INFO("pathselftest %s:   corner pairs %s", c.map.data(), corner_all.text().data());
				ZONETOOL_INFO("pathselftest %s:   linked pairs %s", c.map.data(), linked.text().data());
				ZONETOOL_INFO("pathselftest %s:   %llu traces in %.0f ms (%.2f M/s)", c.map.data(), pairs, vis_ms,
					vis_ms > 0.0 ? static_cast<double>(pairs) / vis_ms / 1000.0 : 0.0);
				const auto top_blockers = top_counts(blockers, 8);
				for (const auto& [name, count] : top_blockers)
				{
					ZONETOOL_INFO("pathselftest %s:   stored visible, traced blocked by %s: %llu", c.map.data(), name.data(), count);
				}

				entry["vis"] = {
					{"plain", plain_all.to_json()}, {"corner", corner_all.to_json()}, {"linked", linked.to_json()},
					{"pairs", pairs}, {"ms", vis_ms}, {"pass", plain_pass}, {"target", kVisTarget}, {"examples", mismatches},
					{"blockers", counts_json(blockers)},
				};

				// the zone nodes' rows (IW's: traced from the zone node's own point, research r13)
				if (zones && static_cast<std::uint64_t>(paths->visBytes) * 8 >= triangle_bits(n))
				{
					std::vector<confusion> to_nodes(workers), to_zones(workers);
					parallel_for(zones, workers, [&](const std::size_t item, const unsigned int w)
					{
						const auto z = r + item;
						const auto from = above(nodes[z], eye);
						for (auto j = 0ull; j < z; j++)
						{
							const auto seen = world->sight(from, above(nodes[j], eye), sight_mask);
							(j < r ? to_nodes[w] : to_zones[w]).add(bit(paths->pathVis, triangle_bits(z) + j), seen);
						}
					});
					confusion zn{}, zz{};
					for (auto w = 0u; w < workers; w++)
					{
						zn.add(to_nodes[w]);
						zz.add(to_zones[w]);
					}
					ZONETOOL_INFO("pathselftest %s:   zone rows, zone to node %s", c.map.data(), zn.text().data());
					ZONETOOL_INFO("pathselftest %s:   zone rows, zone to zone %s", c.map.data(), zz.text().data());
					entry["zone_vis"] = {{"to_nodes", zn.to_json()}, {"to_zones", zz.to_json()}};
				}

				// no-peek rows: s16 rowIndex[N], then rows of N/8 + 1 bytes (0x140380BC0 / BB0)
				const auto stride = n / 8 + 1;
				if (paths->pathNoPeekVis && static_cast<std::uint64_t>(paths->noPeekVisBytes) >= 2 * n)
				{
					const auto* index = reinterpret_cast<const std::int16_t*>(paths->pathNoPeekVis);
					const auto* rows = paths->pathNoPeekVis + 2 * n;
					confusion nopeek{};
					std::uint64_t row_count = 0;
					for (auto a = 0ull; a < r; a++)
					{
						const auto row = index[a];
						if (row < 0 || 2 * n + (static_cast<std::uint64_t>(row) + 1) * stride > static_cast<std::uint64_t>(paths->noPeekVisBytes))
						{
							continue;
						}
						row_count++;
						for (auto b = 0ull; b < r; b++)
						{
							if (b == a)
							{
								continue;
							}
							const auto hi = std::max(a, b);
							const auto lo = std::min(a, b);
							nopeek.add(bit(rows + static_cast<std::uint64_t>(row) * stride, b), traced[triangle_bits(hi) + lo] != 0);
						}
					}
					ZONETOOL_INFO("pathselftest %s:   no-peek rows (%llu) %s", c.map.data(), row_count, nopeek.text().data());
					entry["nopeek"] = nopeek.to_json();
					entry["nopeek"]["rows"] = row_count;
				}
			}
			else
			{
				ZONETOOL_WARNING("pathselftest %s: pathVis missing or short (%d bytes for %llu regular nodes), sight not compared", c.map.data(), paths->visBytes, r);
			}

			// sky bits: N bits after the 33-byte exposure records (Path_NodeExposedToSky 0x14037B480)
			const auto sky_offset = n * 33;
			if (paths->pathExposure && static_cast<std::uint64_t>(paths->exposureBytes) >= sky_offset + (n + 7) / 8)
			{
				const auto sky_started = std::chrono::steady_clock::now();
				std::vector<std::uint8_t> sky_up(n, 0), sky_cone(n, 0);
				std::vector<double> ceiling(n, -1.0); // height of the first mask_sky hit straight up, -1 for none / sky
				parallel_for(n, workers, [&](const std::size_t i, const unsigned int)
				{
					const auto from = above(nodes[i], sky_height);
					sky_up[i] = world->sky(from);
					sky_cone[i] = sky_up[i] || world->sky(from, sky_tilt);
					const auto hit = world->first_hit(from, {from[0], from[1], from[2] + kSkyRay}, cm_trace::mask_sky);
					if (hit.hit && !(hit.contents & cm_trace::contents_sky))
					{
						ceiling[i] = hit.position[2] - nodes[i].constant.vLocalOrigin[2];
					}
				});
				const auto sky_ms = elapsed_ms(sky_started);

				confusion regular_sky{}, zone_sky{}, regular_cone{};
				std::uint64_t stored_set = 0;
				std::map<std::string, std::uint64_t> sky_misses[2]; // [stored]: what the vertical ray hit
				auto sky_examples = json::array();
				auto sky_nodes = json::array();
				for (auto i = 0ull; i < n; i++)
				{
					const auto stored = bit(paths->pathExposure + sky_offset, i);
					stored_set += stored;
					(i < r ? regular_sky : zone_sky).add(stored, sky_up[i] != 0);
					if (i >= r)
					{
						continue;
					}
					regular_cone.add(stored, sky_cone[i] != 0);
					if (node_detail)
					{
						sky_nodes.push_back({stored, sky_up[i] != 0, sky_cone[i] != 0, ceiling[i]});
					}
					if (stored != (sky_up[i] != 0))
					{
						const auto from = above(nodes[i], sky_height);
						const auto hit = world->first_hit(from, {from[0], from[1], from[2] + kSkyRay}, cm_trace::mask_sky);
						sky_misses[stored][blocker_name(*world, hit)]++;
						if (sky_examples.size() < example_count)
						{
							const auto& o = nodes[i].constant.vLocalOrigin;
							sky_examples.push_back({
								{"node", i}, {"stored", stored}, {"origin", {o[0], o[1], o[2]}}, {"hit", blocker_name(*world, hit)},
								{"ceiling", ceiling[i]}, {"type", nodes[i].constant.type},
							});
						}
					}
				}

				if (stored_set == 0)
				{
					// a port compiled without traces: nothing to compare with
					std::uint64_t outdoors = 0, outdoors_cone = 0;
					for (auto i = 0ull; i < r; i++)
					{
						outdoors += sky_up[i];
						outdoors_cone += sky_cone[i];
					}
					ZONETOOL_INFO("pathselftest %s: sky bits all 0 in the path data (not traced there), sky not compared; traced outdoors %llu of %llu regular nodes (%llu with the %.0f-degree cone) in %.0f ms",
						c.map.data(), outdoors, r, outdoors_cone, sky_tilt, sky_ms);
					entry["sky"] = {{"compared", false}, {"traced_outdoors", outdoors}, {"traced_outdoors_cone", outdoors_cone}, {"ms", sky_ms}};
				}
				else
				{
					const auto sky_pass = regular_sky.agreement() >= kSkyTarget;
					map_pass &= sky_pass;
					sky_text = utils::string::va("%.2f%% (cone %.2f%%)", regular_sky.agreement(), regular_cone.agreement());
					ZONETOOL_INFO("pathselftest %s: sky, vertical ray from +%.0f, mask 0x%X: regular nodes %s [%s, target %.1f%%]",
						c.map.data(), sky_height, cm_trace::mask_sky, regular_sky.text().data(), sky_pass ? "pass" : "FAIL", kSkyTarget);
					ZONETOOL_INFO("pathselftest %s:   with 4 more rays at %.0f degrees (any reaching sky): %s", c.map.data(), sky_tilt, regular_cone.text().data());
					if (zones)
					{
						ZONETOOL_INFO("pathselftest %s:   zone nodes, vertical %s", c.map.data(), zone_sky.text().data());
					}
					ZONETOOL_INFO("pathselftest %s:   %llu nodes in %.0f ms", c.map.data(), n, sky_ms);
					for (const auto& [name, count] : top_counts(sky_misses[1], 6))
					{
						ZONETOOL_INFO("pathselftest %s:   stored sky, vertical ray hit %s: %llu", c.map.data(), name.data(), count);
					}
					for (const auto& [name, count] : top_counts(sky_misses[0], 4))
					{
						ZONETOOL_INFO("pathselftest %s:   stored indoors, vertical ray hit %s: %llu", c.map.data(), name.data(), count);
					}
					entry["sky"] = {
						{"compared", true}, {"regular", regular_sky.to_json()}, {"cone", regular_cone.to_json()}, {"zones", zone_sky.to_json()},
						{"ms", sky_ms}, {"pass", sky_pass}, {"target", kSkyTarget},
						{"stored_sky_ray_hit", counts_json(sky_misses[1])}, {"stored_indoors_ray_hit", counts_json(sky_misses[0])},
						{"examples", sky_examples},
					};
					if (node_detail)
					{
						entry["sky"]["nodes"] = sky_nodes; // [stored, vertical, cone, ceiling]
					}
				}
			}
			else
			{
				ZONETOOL_INFO("pathselftest %s: no exposure data, sky not compared", c.map.data());
			}

			// the strategy layer's traced parts on this map's own nodes (S4, 2026-10-08)
			const auto exposure_ok = paths->pathExposure && static_cast<std::uint64_t>(paths->exposureBytes) >= n * 33 + (n + 7) / 8 &&
				paths->pathVis && static_cast<std::uint64_t>(paths->visBytes) * 8 >= triangle_bits(n);
			if (exposure_ok)
			{
				const auto layer_started = std::chrono::steady_clock::now();
				const auto* stored = paths->pathExposure;
				const auto base = path_strategy::triangle_matrix(paths->pathVis, n);
				std::vector<std::uint8_t> traffic(n);
				for (auto i = 0ull; i < n; i++)
				{
					traffic[i] = stored[i * 33 + 32];
				}

				// [kind][block]: kind 0 regular non-corner viewers, 1 corner, 2 zone nodes
				struct block_score
				{
					std::uint64_t exact{}, within_1{}, total{};
					void add(const unsigned int ours, const unsigned int theirs)
					{
						this->exact += ours == theirs;
						this->within_1 += (ours > theirs ? ours - theirs : theirs - ours) <= 1;
						this->total++;
					}
					double share() const { return this->total ? 100.0 * static_cast<double>(this->exact) / static_cast<double>(this->total) : 0.0; }
					double share_1() const { return this->total ? 100.0 * static_cast<double>(this->within_1) / static_cast<double>(this->total) : 0.0; }
				};
				const char* kind_names[3] = {"regular", "corner", "zone"};
				auto kind_of = [&](const std::uint64_t i)
				{
					return i >= r ? 2 : path_strategy::is_corner(nodes[i].constant.type) ? 1 : 0;
				};
				auto score = [&](const std::vector<unsigned char>& records, std::array<std::array<block_score, 4>, 3>& by_kind,
					std::array<block_score, 4>& all, double* block3_pearson)
				{
					double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0, count = 0;
					for (auto i = 0ull; i < n; i++)
					{
						const auto k = kind_of(i);
						for (auto b = 0u; b < 4; b++)
						{
							for (auto s = 0u; s < 8; s++)
							{
								const unsigned int ours = records[i * 33 + b * 8 + s];
								const unsigned int theirs = stored[i * 33 + b * 8 + s];
								by_kind[k][b].add(ours, theirs);
								all[b].add(ours, theirs);
								if (b == 3)
								{
									sx += ours; sy += theirs; sxx += 1.0 * ours * ours; syy += 1.0 * theirs * theirs; sxy += 1.0 * ours * theirs; count++;
								}
							}
						}
					}
					const auto cov = sxy - sx * sy / count;
					const auto den = std::sqrt((sxx - sx * sx / count) * (syy - sy * sy / count));
					*block3_pearson = den > 0.0 ? cov / den : 0.0;
				};
				auto scores_json = [&](const std::array<std::array<block_score, 4>, 3>& by_kind, const std::array<block_score, 4>& all)
				{
					json j = json::object();
					const char* block_names[4] = {"stand", "crouch", "prone", "traffic_weighted"};
					for (auto b = 0u; b < 4; b++)
					{
						json blk = {{"exact", all[b].share()}, {"within_1", all[b].share_1()}, {"entries", all[b].total}};
						for (auto k = 0u; k < 3; k++)
						{
							blk[kind_names[k]] = {{"exact", by_kind[k][b].share()}, {"within_1", by_kind[k][b].share_1()}, {"entries", by_kind[k][b].total}};
						}
						j[block_names[b]] = blk;
					}
					return j;
				};

				// 1. IW's own pathVis and no-peek rows: stand is a check of the rule, crouch / prone
				// of the traced heights
				auto iw_visible = base;
				path_strategy::apply_nopeek(iw_visible, n, paths->pathNoPeekVis, paths->pathNoPeekVis ? static_cast<std::size_t>(paths->noPeekVisBytes) : 0);
				std::vector<unsigned char> records(n * 33, 0);
				path_strategy::exposure(nodes, n, iw_visible, traffic, world.get(), strategy, records.data());
				std::array<std::array<block_score, 4>, 3> by_kind{};
				std::array<block_score, 4> all{};
				double block3_pearson = 0.0;
				score(records, by_kind, all, &block3_pearson);

				// monotonic: crouch <= stand and prone <= crouch, ours and IW's
				std::uint64_t mono[2][2]{}, entries = 0;
				for (auto i = 0ull; i < n; i++)
				{
					for (auto s = 0u; s < 8; s++)
					{
						entries++;
						mono[0][0] += records[i * 33 + 8 + s] <= records[i * 33 + s];
						mono[0][1] += records[i * 33 + 16 + s] <= records[i * 33 + 8 + s];
						mono[1][0] += stored[i * 33 + 8 + s] <= stored[i * 33 + s];
						mono[1][1] += stored[i * 33 + 16 + s] <= stored[i * 33 + 8 + s];
					}
				}

				const auto stand_pass = all[0].share() >= kStandExposureTarget;
				const auto crouch_pass = all[1].share() >= kCrouchExposureTarget;
				const auto prone_pass = all[2].share() >= kProneExposureTarget;
				map_pass &= stand_pass && crouch_pass && prone_pass;
				ZONETOOL_INFO("pathselftest %s: exposure from its own pathVis + no-peek rows: stand %.2f%% exact [%s, target %.1f%%], crouch (+%.0f) %.2f%% (within 1: %.2f%%) [%s, %.1f%%], prone (+%.0f) %.2f%% (%.2f%%) [%s, %.1f%%], block 3 (x0.1 its traffic) %.2f%% exact, Pearson %.3f",
					c.map.data(), all[0].share(), stand_pass ? "pass" : "FAIL", kStandExposureTarget, strategy.crouch, all[1].share(), all[1].share_1(),
					crouch_pass ? "pass" : "FAIL", kCrouchExposureTarget, strategy.prone, all[2].share(), all[2].share_1(), prone_pass ? "pass" : "FAIL",
					kProneExposureTarget, all[3].share(), block3_pearson);
				for (auto k = 0u; k < 3; k++)
				{
					ZONETOOL_INFO("pathselftest %s:   %s viewers (%llu entries): stand %.2f%%, crouch %.2f%% (%.2f%%), prone %.2f%% (%.2f%%)",
						c.map.data(), kind_names[k], by_kind[k][0].total, by_kind[k][0].share(), by_kind[k][1].share(), by_kind[k][1].share_1(),
						by_kind[k][2].share(), by_kind[k][2].share_1());
				}
				ZONETOOL_INFO("pathselftest %s:   crouch <= stand %.2f%% (theirs %.2f%%), prone <= crouch %.2f%% (theirs %.2f%%)", c.map.data(),
					100.0 * mono[0][0] / entries, 100.0 * mono[1][0] / entries, 100.0 * mono[0][1] / entries, 100.0 * mono[1][1] / entries);
				entry["exposure"] = scores_json(by_kind, all);
				entry["exposure"]["block3_pearson"] = block3_pearson;
				entry["exposure"]["crouch_height"] = strategy.crouch;
				entry["exposure"]["prone_height"] = strategy.prone;
				entry["exposure"]["pass"] = stand_pass && crouch_pass && prone_pass;
				entry["exposure"]["targets"] = {{"stand", kStandExposureTarget}, {"crouch", kCrouchExposureTarget}, {"prone", kProneExposureTarget}};
				entry["exposure"]["monotonic"] = {
					{"crouch_le_stand", 100.0 * mono[0][0] / entries}, {"prone_le_crouch", 100.0 * mono[0][1] / entries},
					{"theirs_crouch_le_stand", 100.0 * mono[1][0] / entries}, {"theirs_prone_le_crouch", 100.0 * mono[1][1] / entries},
				};

				// 2. traced no-peek rows (what a port ships) bit for bit, and the stand block they give
				unsigned int traced_rows = 0;
				const auto rows = path_strategy::trace_nopeek(nodes, n, *world, strategy, &traced_rows);
				std::uint64_t stored_rows = 0;
				if (paths->pathNoPeekVis && static_cast<std::uint64_t>(paths->noPeekVisBytes) >= 2 * n)
				{
					for (auto i = 0ull; i < n; i++)
					{
						std::int16_t index;
						std::memcpy(&index, &paths->pathNoPeekVis[2 * i], sizeof(index));
						stored_rows += index >= 0;
					}
				}
				const auto same_layout = paths->pathNoPeekVis && static_cast<std::uint64_t>(paths->noPeekVisBytes) == rows.size() &&
					std::memcmp(paths->pathNoPeekVis, rows.data(), 2 * n) == 0;
				confusion row_bits{}, row_zone_bits{};
				if (same_layout)
				{
					const auto stride = n / 8 + 1;
					for (auto k = 0ull; k < traced_rows; k++)
					{
						const auto* ours = &rows[2 * n + k * stride];
						const auto* theirs = &paths->pathNoPeekVis[2 * n + k * stride];
						for (auto j = 0ull; j < n; j++)
						{
							(j < r ? row_bits : row_zone_bits).add(bit(theirs, j), bit(ours, j));
						}
					}
				}
				auto traced_visible = base;
				path_strategy::apply_nopeek(traced_visible, n, rows.data(), rows.size());
				std::vector<unsigned char> traced_records(n * 33, 0);
				path_strategy::exposure(nodes, n, traced_visible, traffic, world.get(), strategy, traced_records.data());
				std::array<std::array<block_score, 4>, 3> traced_by_kind{};
				std::array<block_score, 4> traced_all{};
				double traced_pearson = 0.0;
				score(traced_records, traced_by_kind, traced_all, &traced_pearson);

				ZONETOOL_INFO("pathselftest %s:   no-peek rows traced: %u rows (theirs %llu, %s index), bits to regular nodes %s, to zone nodes %s",
					c.map.data(), traced_rows, stored_rows, same_layout ? "same" : "a different", row_bits.text().data(), row_zone_bits.text().data());
				ZONETOOL_INFO("pathselftest %s:   with the traced rows: stand %.2f%% exact (corner viewers %.2f%%), crouch %.2f%%, prone %.2f%%",
					c.map.data(), traced_all[0].share(), traced_by_kind[1][0].share(), traced_all[1].share(), traced_all[2].share());
				entry["nopeek_traced"] = {
					{"rows", traced_rows}, {"stored_rows", stored_rows}, {"same_index", same_layout},
					{"bits_regular", row_bits.to_json()}, {"bits_zone", row_zone_bits.to_json()},
					{"exposure", scores_json(traced_by_kind, traced_all)},
				};

				// 3. its zones' indoor share (0x14037EEC0) with traced sky bits against its own sky bits:
				// level.outside_zones is the zones under 0.25
				if (zones && paths->pathZones && static_cast<std::uint64_t>(paths->zonesBytes) >= n)
				{
					const auto zone_count = static_cast<unsigned int>(zones);
					const auto theirs = path_strategy::indoor_share(paths->pathZones, r, zone_count, stored + n * 33);
					auto vertical_settings = strategy;
					vertical_settings.sky_tilt = 0.0;
					auto cone_settings = strategy;
					cone_settings.sky_tilt = sky_tilt;
					const auto vertical_sky = path_strategy::trace_sky(nodes, n, *world, vertical_settings);
					const auto cone_sky = path_strategy::trace_sky(nodes, n, *world, cone_settings);
					json outdoor = json::object();
					const std::array<std::pair<const char*, const std::vector<unsigned char>*>, 2> variants{{{"vertical", &vertical_sky}, {"cone", &cone_sky}}};
					for (const auto& [name, sky_bits] : variants)
					{
						const auto ours = path_strategy::indoor_share(paths->pathZones, r, zone_count, sky_bits->data());
						unsigned int out_theirs = 0, out_ours = 0, out_both = 0;
						double error_sum = 0.0;
						unsigned int with_members = 0;
						for (auto z = 0u; z < zone_count; z++)
						{
							if (theirs[z] < 0.0)
							{
								continue;
							}
							with_members++;
							const auto a = theirs[z] < path_strategy::kOutdoorIndoorShare;
							const auto b = ours[z] < path_strategy::kOutdoorIndoorShare;
							out_theirs += a;
							out_ours += b;
							out_both += a && b;
							error_sum += std::abs(ours[z] - theirs[z]);
						}
						ZONETOOL_INFO("pathselftest %s:   outdoor zones (indoor share < %.2f) with %s sky: theirs %u, ours %u, both %u of %u zones; indoor share off by %.3f on average",
							c.map.data(), path_strategy::kOutdoorIndoorShare, name, out_theirs, out_ours, out_both, with_members,
							with_members ? error_sum / with_members : 0.0);
						outdoor[name] = {{"theirs", out_theirs}, {"ours", out_ours}, {"both", out_both}, {"zones", with_members},
							{"mean_abs_share_error", with_members ? error_sum / with_members : 0.0}};
					}
					entry["outdoor_zones"] = outdoor;
				}
				const auto layer_ms = elapsed_ms(layer_started);
				ZONETOOL_INFO("pathselftest %s:   strategy-layer checks in %.0f ms", c.map.data(), layer_ms);
				entry["layer_ms"] = layer_ms;
			}

			// floor and headroom probes on the regular nodes
			{
				const auto probe_started = std::chrono::steady_clock::now();
				std::vector<double> floor_gap(r, -1.0), headroom(r, 0.0);
				// a second probe from the exact floor hit (a snapped point) must find that floor
				// again, not start inside it (S2 review, 2026-10-08)
				std::vector<std::uint8_t> refloor_lost(r, 0);
				parallel_for(r, workers, [&](const std::size_t i, const unsigned int)
				{
					const auto floor = world->floor(above(nodes[i], kFloorProbeStart), kFloorProbeDrop);
					if (floor)
					{
						floor_gap[i] = std::abs(nodes[i].constant.vLocalOrigin[2] - *floor);
						const auto& o = nodes[i].constant.vLocalOrigin;
						const auto again = world->floor({o[0], o[1], *floor}, kFloorProbeDrop);
						refloor_lost[i] = !again || std::abs(*again - *floor) > 0.05;
					}
					headroom[i] = world->clearance(above(nodes[i], 1.0), kHeadroomRay);
				});
				const auto probe_ms = elapsed_ms(probe_started);

				std::uint64_t within_1 = 0, within_8 = 0, none = 0, refloor_lost_count = 0;
				std::vector<double> gaps, no_stand, stand;
				std::uint64_t low_stand = 0;
				for (auto i = 0ull; i < r; i++)
				{
					refloor_lost_count += refloor_lost[i];
					if (floor_gap[i] < 0.0)
					{
						none++;
					}
					else
					{
						gaps.push_back(floor_gap[i]);
						within_1 += floor_gap[i] <= 1.0;
						within_8 += floor_gap[i] <= 8.0;
					}
					if (nodes[i].constant.spawnflags & 4)
					{
						no_stand.push_back(headroom[i]);
					}
					else
					{
						stand.push_back(headroom[i]);
						low_stand += headroom[i] + 1.0 < kStandHeight;
					}
				}

				ZONETOOL_INFO("pathselftest %s: floor probe (+%.0f down %.0f, mask 0x%X): %llu of %llu nodes within 1 unit, %llu within 8, %llu found no floor, median gap %.2f; probe again from the hit lost it on %llu",
					c.map.data(), kFloorProbeStart, kFloorProbeDrop, cm_trace::mask_floor, within_1, r, within_8, none, median(gaps), refloor_lost_count);
				ZONETOOL_INFO("pathselftest %s:   headroom median %.0f on no-stand nodes (%zu), %.0f on the rest (%llu of them under %.0f); probes %.0f ms",
					c.map.data(), median(no_stand), no_stand.size(), median(stand), low_stand, kStandHeight, probe_ms);
				entry["floor"] = {
					{"within_1", within_1}, {"within_8", within_8}, {"none", none}, {"median_gap", median(gaps)}, {"refloor_lost", refloor_lost_count},
					{"headroom_no_stand_median", median(no_stand)}, {"no_stand_nodes", no_stand.size()},
					{"headroom_stand_median", median(stand)}, {"stand_nodes_under_stand_height", low_stand}, {"ms", probe_ms},
				};
			}

			const auto map_ms = elapsed_ms(map_started);
			entry["pass"] = map_pass;
			entry["ms"] = map_ms;
			report.push_back(entry);
			all_pass &= map_pass;

			ZONETOOL_INFO("pathselftest %s: %s in %.1f s", c.map.data(), map_pass ? "PASS" : "FAIL", map_ms / 1000.0);
			summary.push_back(utils::string::va("%-20s %s  vis %s  sky %s  %.1f s", c.map.data(), map_pass ? "PASS" : "FAIL",
				vis_text.data(), sky_text.data(), map_ms / 1000.0));
		}

		ZONETOOL_INFO("pathselftest summary (targets: pairs without a corner node %.1f%%, sky %.1f%%):", kVisTarget, kSkyTarget);
		for (const auto& line : summary)
		{
			ZONETOOL_INFO("  %s", line.data());
		}

		if (!out.empty())
		{
			if (utils::io::write_file(out, report.dump(1)))
			{
				ZONETOOL_INFO("pathselftest: wrote %s", out.data());
			}
			else
			{
				ZONETOOL_ERROR("pathselftest: cannot write %s", out.data());
			}
		}

		ZONETOOL_INFO("pathselftest: %s", all_pass ? "PASS" : "FAIL");
		return all_pass;
	}
}
