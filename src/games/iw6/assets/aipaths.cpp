#include <std_include.hpp>
#include "aipaths.hpp"
#include "path_build.hpp"
#include "path_strategy.hpp"

#include <h1/structs.hpp>

#include <utils/io.hpp>

#include <chrono>

// Bot navigation of the ported MW3 maps needs the Bot Warfare waypoints (IW5 mod by ineedbots) on top
// of the MW3 Survival-mode paths. The face-off (_ss) maps have no vanilla AI paths at all, so their
// graph comes entirely from Bot Warfare waypoints.
//
// Inputs: <name>.iw6aipaths is the IW6 layout (dump() writes it). <name>.aipaths is the H1 layout of
// the MW3 Survival PathData; parse_h1 converts its node types and re-indexes pathVis from the IW5
// grid (bit i*N + j) to the IW6 triangle (bit i*(i-1)/2 + j, Path_NodesVisible 0x14037D680).

namespace zonetool::iw6
{
	namespace
	{
		// PathData::version of Ghosts' own maps, read from a native dump of mp_dome_ns_path
		// (H1's is 26). The game refuses paths from a different version.
		constexpr unsigned short iw6_pathdata_version = 21;

		std::unordered_map<std::uint16_t, std::uint16_t> h1_to_iw6_node_type =
		{
			{zonetool::h1::NODE_ERROR, NODE_ERROR},
			{zonetool::h1::NODE_PATHNODE, NODE_PATHNODE},
			{zonetool::h1::NODE_COVER_STAND, NODE_COVER_STAND},
			{zonetool::h1::NODE_COVER_CROUCH, NODE_COVER_CROUCH},
			{zonetool::h1::NODE_COVER_CROUCH_WINDOW, NODE_COVER_CROUCH_WINDOW},
			{zonetool::h1::NODE_COVER_PRONE, NODE_COVER_PRONE},
			{zonetool::h1::NODE_COVER_RIGHT, NODE_COVER_RIGHT},
			{zonetool::h1::NODE_COVER_LEFT, NODE_COVER_LEFT},
			{zonetool::h1::NODE_COVER_WIDE_RIGHT, NODE_COVER_RIGHT},
			{zonetool::h1::NODE_COVER_WIDE_LEFT, NODE_COVER_LEFT},
			{zonetool::h1::NODE_COVER_MULTI, NODE_COVER_MULTI},
			{zonetool::h1::NODE_AMBUSH, NODE_AMBUSH},
			{zonetool::h1::NODE_EXPOSED, NODE_EXPOSED},
			{zonetool::h1::NODE_CONCEALMENT_STAND, NODE_CONCEALMENT_STAND},
			{zonetool::h1::NODE_CONCEALMENT_CROUCH, NODE_CONCEALMENT_CROUCH},
			{zonetool::h1::NODE_CONCEALMENT_PRONE, NODE_CONCEALMENT_PRONE},
			{zonetool::h1::NODE_DOOR, NODE_DOOR},
			{zonetool::h1::NODE_DOOR_INTERIOR, NODE_DOOR_INTERIOR},
			{zonetool::h1::NODE_SCRIPTED, NODE_SCRIPTED},
			{zonetool::h1::NODE_NEGOTIATION_BEGIN, NODE_NEGOTIATION_BEGIN},
			{zonetool::h1::NODE_NEGOTIATION_END, NODE_NEGOTIATION_END},
			{zonetool::h1::NODE_TURRET, NODE_TURRET},
			{zonetool::h1::NODE_GUARD, NODE_GUARD},
			{zonetool::h1::NODE_PATHNODE_3D, NODE_PATHNODE_3D},
			{zonetool::h1::NODE_COVER_UP_3D, NODE_COVER_UP_3D},
			{zonetool::h1::NODE_COVER_RIGHT_3D, NODE_COVER_RIGHT_3D},
			{zonetool::h1::NODE_COVER_LEFT_3D, NODE_COVER_LEFT_3D},
			{zonetool::h1::NODE_EXPOSED_3D, NODE_EXPOSED_3D},
			{zonetool::h1::NODE_SCRIPTED_3D, NODE_SCRIPTED_3D},
			{zonetool::h1::NODE_NEGOTIATION_BEGIN_3D, NODE_NEGOTIATION_BEGIN_3D},
			{zonetool::h1::NODE_NEGOTIATION_END_3D, NODE_NEGOTIATION_END_3D},
			{32u, NODE_JUMP}, // h1-mod extension, see iw6/converter/h1/assets/aipaths.cpp
			{33u, NODE_JUMP_ATTACK},
		};

		std::uint16_t convert_h1_node_type(const std::uint16_t type)
		{
			const auto iter = h1_to_iw6_node_type.find(type);
			if (iter == h1_to_iw6_node_type.end())
			{
				ZONETOOL_WARNING("Unmapped h1 pathnode type %u, using NODE_PATHNODE", type);
				return NODE_PATHNODE;
			}
			return iter->second;
		}

		void parse_node_tree_children(assetmanager::reader& read, pathnode_tree_t** node_tree)
		{
			const auto tree = read.read_single<pathnode_tree_t>();
			*node_tree = tree;

			if (tree->axis < 0)
			{
				tree->u.s.nodes = read.read_array<unsigned short>();
			}
			else
			{
				for (auto i = 0; i < 2; i++)
				{
					parse_node_tree_children(read, &tree->u.child[i]);
				}
			}
		}

		// pathnode_tree_t, PathDynamicNodeGroup and pathlink_s are laid out identically in H1 and
		// IW6, so the tree parser serves both formats.
		void parse_node_tree(assetmanager::reader& read, pathnode_tree_t* node_tree)
		{
			if (node_tree->axis < 0)
			{
				node_tree->u.s.nodes = read.read_array<unsigned short>();
			}
			else
			{
				for (auto i = 0; i < 2; i++)
				{
					parse_node_tree_children(read, &node_tree->u.child[i]);
				}
			}
		}

		void parse_tail(assetmanager::reader& read, PathData* asset)
		{
			asset->pathVis = read.read_array<unsigned char>();

			asset->nodeTree = read.read_array<pathnode_tree_t>();
			for (auto i = 0; i < asset->nodeTreeCount; i++)
			{
				parse_node_tree(read, &asset->nodeTree[i]);
			}

			asset->dynamicNodeGroups = read.read_array<PathDynamicNodeGroup>();
			for (auto i = 0; i < asset->dynamicNodeGroupCount; i++)
			{
				asset->dynamicNodeGroups[i].nodeTree = read.read_array<pathnode_tree_t>();
				for (auto o = 0; o < asset->dynamicNodeGroups[i].nodeTreeCount; o++)
				{
					parse_node_tree(read, &asset->dynamicNodeGroups[i].nodeTree[o]);
				}
			}

			asset->pathExposure = read.read_array<unsigned char>();
			asset->pathNoPeekVis = read.read_array<unsigned char>();
			asset->pathZones = read.read_array<unsigned char>();
			asset->pathDynStates = read.read_array<unsigned char>();

			// a count without data would make the game read past the end of the zone
			if (!asset->pathVis) asset->visBytes = 0;
			if (!asset->nodeTree) asset->nodeTreeCount = 0;
			if (!asset->dynamicNodeGroups) asset->dynamicNodeGroupCount = 0;
			if (!asset->pathExposure) asset->exposureBytes = 0;
			if (!asset->pathNoPeekVis) asset->noPeekVisBytes = 0;
			if (!asset->pathZones) asset->zonesBytes = 0;
			if (!asset->pathDynStates) asset->dynStatesBytes = 0;
		}

		bool vis_bit(const unsigned char* vis, const std::uint64_t bit)
		{
			return (vis[bit >> 3] >> (bit & 7)) & 1;
		}

		// 2026-10-08. MW3 / IW5 stores node visibility as a grid of N-bit rows, bit i*N + j for i < j,
		// ceil(N(N-1)/8) bytes, and ZoneTool's IW5 -> H1 converter copies it unchanged. Ghosts
		// reads a packed lower triangle, bit i*(i-1)/2 + j for i > j, ceil(N(N-1)/16) bytes.
		// Copied unconverted, every bot visibility query on the ports read the wrong bit: linked
		// neighbours tested visible on 3-12% of pairs (the random density) against 98.6-99.7%
		// on Ghosts' own maps. Converted, 99.2-100% of the ports' linked pairs read visible.
		//
		// Only a buffer of exactly the grid size is converted, so a real triangle is never
		// touched. IW5 only sets the upper half (its N(N-1) bits stop before row N-1), so
		// new bit i*(i-1)/2 + j = grid bit j*N + i. Appending nodes (zone nodes) only appends
		// triangle rows, so later passes can extend the result in place.
		void convert_iw5_vis(const std::string& name, PathData* asset, zone_memory* mem)
		{
			const std::uint64_t n = asset->nodeCount;
			if (!asset->pathVis || n < 2)
			{
				return;
			}

			const auto grid_bytes = (n * (n - 1) + 7) / 8;
			const auto triangle_bytes = (n * (n - 1) / 2 + 7) / 8;
			const auto vis_bytes = static_cast<std::uint64_t>(asset->visBytes);

			if (vis_bytes == triangle_bytes || grid_bytes == triangle_bytes) // N <= 3 is ambiguous
			{
				return;
			}

			if (vis_bytes != grid_bytes)
			{
				ZONETOOL_WARNING("aipaths \"%s\": pathVis is %llu bytes, neither IW5's grid (%llu) nor IW6's triangle (%llu) for %llu nodes; left as is",
					name.data(), vis_bytes, grid_bytes, triangle_bytes, n);
				return;
			}

			const auto* grid = asset->pathVis;
			auto* triangle = mem->allocate<unsigned char>(triangle_bytes);
			std::uint64_t set = 0;

			for (std::uint64_t i = 1; i < n; i++)
			{
				const auto row = i * (i - 1) / 2;
				for (std::uint64_t j = 0; j < i; j++)
				{
					if (vis_bit(grid, j * n + i))
					{
						const auto bit = row + j;
						triangle[bit >> 3] |= static_cast<unsigned char>(1u << (bit & 7));
						set++;
					}
				}
			}

			asset->pathVis = triangle;
			asset->visBytes = static_cast<int>(triangle_bytes);

			ZONETOOL_INFO("aipaths \"%s\": pathVis re-indexed from IW5's grid to IW6's triangle (%llu -> %llu bytes, %llu visible pairs)",
				name.data(), grid_bytes, triangle_bytes, set);
		}

		void write_node_tree_children(zone_buffer* buf, pathnode_tree_t* data, pathnode_tree_t** dest)
		{
			if (const auto written_tree = buf->find_sub_buffer(data))
			{
				*dest = written_tree;
				return;
			}

			buf->align(3);
			const auto tree = buf->write(data);
			buf->clear_pointer(dest);

			if (data->axis < 0)
			{
				buf->align(1);
				buf->write(data->u.s.nodes, data->u.s.nodeCount);
				buf->clear_pointer(&tree->u.s.nodes);
			}
			else
			{
				for (auto i = 0; i < 2; i++)
				{
					if (data->u.child[i])
					{
						write_node_tree_children(buf, data->u.child[i], &tree->u.child[i]);
					}
				}
			}
		}

		void write_node_tree(zone_buffer* buf, pathnode_tree_t* data, pathnode_tree_t* dest)
		{
			if (data->axis < 0)
			{
				buf->align(1);
				buf->write(data->u.s.nodes, data->u.s.nodeCount);
				buf->clear_pointer(&dest->u.s.nodes);
			}
			else
			{
				for (auto i = 0; i < 2; i++)
				{
					if (data->u.child[i])
					{
						write_node_tree_children(buf, data->u.child[i], &dest->u.child[i]);
					}
				}
			}
		}


		void dump_node_tree_children(assetmanager::dumper& dumper, pathnode_tree_t* node_tree)
		{
			dumper.dump_single(node_tree);

			if (node_tree->axis < 0)
			{
				dumper.dump_array(node_tree->u.s.nodes, node_tree->u.s.nodeCount);
			}
			else
			{
				for (auto i = 0; i < 2; i++)
				{
					dump_node_tree_children(dumper, node_tree->u.child[i]);
				}
			}
		}

		void dump_node_tree(assetmanager::dumper& dumper, pathnode_tree_t* node_tree)
		{
			if (node_tree->axis < 0)
			{
				dumper.dump_array(node_tree->u.s.nodes, node_tree->u.s.nodeCount);
			}
			else
			{
				for (auto i = 0; i < 2; i++)
				{
					dump_node_tree_children(dumper, node_tree->u.child[i]);
				}
			}
		}
	}

	void path_data::add_script_string(scr_string_t* ptr, const char* str)
	{
		for (std::uint32_t i = 0; i < this->script_strings.size(); i++)
		{
			if (this->script_strings[i].first == ptr)
			{
				return;
			}
		}
		this->script_strings.push_back(std::pair<scr_string_t*, const char*>(ptr, str));
	}

	const char* path_data::get_script_string(scr_string_t* ptr)
	{
		for (std::uint32_t i = 0; i < this->script_strings.size(); i++)
		{
			if (this->script_strings[i].first == ptr)
			{
				return this->script_strings[i].second;
			}
		}
		return nullptr;
	}

	// The strings are keyed by the address of the node field they belong to. When a pass moves
	// the nodes to a new array, re-key the first count nodes' strings; strings of nodes past
	// count (zone nodes a pass dropped) go.
	void path_data::relocate_script_strings(const pathnode_t* from, const std::size_t count, pathnode_t* to)
	{
		const auto begin = reinterpret_cast<std::uintptr_t>(from);
		const auto end = begin + sizeof(pathnode_t) * count;
		std::vector<std::pair<scr_string_t*, const char*>> moved;
		for (const auto& [ptr, str] : this->script_strings)
		{
			const auto at = reinterpret_cast<std::uintptr_t>(ptr);
			if (at >= begin && at < end)
			{
				moved.emplace_back(reinterpret_cast<scr_string_t*>(reinterpret_cast<std::uintptr_t>(to) + (at - begin)), str);
			}
		}
		this->script_strings = std::move(moved);
	}

#define ADD_SCRIPT_STRING(__node__, __field__) \
	this->add_script_string(&(__node__)->constant.__field__, read.read_string());

	PathData* path_data::parse_iw6(const std::string& name, zone_memory* mem, const bool use_path)
	{
		assetmanager::reader read(mem);
		if (!read.open(name + ".iw6aipaths"s, use_path))
		{
			return nullptr;
		}

		ZONETOOL_INFO("Parsing aipaths \"%s\"...", name.data());

		const auto asset = read.read_single<PathData>();
		asset->name = read.read_string();
		asset->nodes = read.read_array<pathnode_t>();

		for (auto i = 0u; i < asset->nodeCount; i++)
		{
			const auto node = &asset->nodes[i];
			ADD_SCRIPT_STRING(node, targetname);
			ADD_SCRIPT_STRING(node, script_linkName);
			ADD_SCRIPT_STRING(node, script_noteworthy);
			ADD_SCRIPT_STRING(node, target);
			ADD_SCRIPT_STRING(node, animscript);

			if (!asset->parentIndexResolved)
			{
				ADD_SCRIPT_STRING(node, parent.name);
			}

			node->constant.Links = read.read_array<pathlink_s>();
		}

		parse_tail(read, asset);
		read.close();
		return asset;
	}

	PathData* path_data::parse_h1(const std::string& name, zone_memory* mem, const bool use_path)
	{
		assetmanager::reader read(mem);
		if (!read.open(name + ".aipaths"s, use_path))
		{
			return nullptr;
		}

		ZONETOOL_INFO("Parsing aipaths \"%s\" (H1 layout, converting to IW6)...", name.data());

		const auto h1 = read.read_single<zonetool::h1::PathData>();
		h1->name = read.read_string();
		h1->nodes = read.read_array<zonetool::h1::pathnode_t>();

		const auto asset = mem->allocate<PathData>();
		asset->name = h1->name;
		asset->nodeCount = h1->nodeCount;
		asset->nodes = mem->allocate<pathnode_t>(h1->nodeCount);
		asset->parentIndexResolved = h1->parentIndexResolved;
		asset->version = iw6_pathdata_version;
		asset->visBytes = h1->visBytes;
		asset->nodeTreeCount = h1->nodeTreeCount;
		asset->dynamicNodeGroupCount = h1->dynamicNodeGroupCount;
		asset->exposureBytes = h1->exposureBytes;
		asset->noPeekVisBytes = h1->noPeekVisBytes;
		asset->zoneCount = h1->zoneCount;
		asset->zonesBytes = h1->zonesBytes;
		asset->dynStatesBytes = h1->dynStatesBytes;

		for (auto i = 0u; i < asset->nodeCount; i++)
		{
			const auto src = &h1->nodes[i].constant;
			const auto node = &asset->nodes[i];
			const auto dst = &node->constant;

			dst->type = convert_h1_node_type(src->type);
			dst->spawnflags = src->spawnflags;
			dst->animscriptfunc = src->animscriptfunc;
			std::memcpy(&dst->vLocalOrigin, &src->vLocalOrigin, sizeof(float[3]));
			std::memcpy(&dst->___u9, &src->___u9, sizeof(dst->___u9));
			std::memcpy(&dst->parent, &src->parent, sizeof(dst->parent));
			std::memcpy(&dst->___u11, &src->___u11, sizeof(dst->___u11));
			std::memcpy(&dst->wOverlapNode, &src->wOverlapNode, sizeof(short[2]));
			dst->totalLinkCount = src->totalLinkCount;
			// dynamic / transient are runtime state; the zeroed allocation is what the game expects

			// strings follow each node in the dump, in this order
			ADD_SCRIPT_STRING(node, targetname);
			ADD_SCRIPT_STRING(node, script_linkName);
			ADD_SCRIPT_STRING(node, script_noteworthy);
			ADD_SCRIPT_STRING(node, target);
			ADD_SCRIPT_STRING(node, animscript);

			if (!h1->parentIndexResolved)
			{
				ADD_SCRIPT_STRING(node, parent.name);
			}

			dst->Links = reinterpret_cast<pathlink_s*>(read.read_array<zonetool::h1::pathlink_s>());
			if (!dst->Links)
			{
				dst->totalLinkCount = 0;
			}

			read.read_string(); // customangles - IW6 has no such field
		}

		parse_tail(read, asset);
		read.close();

		convert_iw5_vis(name, asset, mem);
		return asset;
	}

#undef ADD_SCRIPT_STRING

	namespace
	{
		std::unordered_map<std::string, unsigned short> waypoint_types =
		{
			{"stand", 13},
			{"crouch", 14},
			{"prone", 15},
		};

		float distance(float* a, float* b)
		{
			return std::sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]));
		}

		pathnode_tree_t* allocate_tree(PathData* asset)
		{
			return &asset->nodeTree[asset->nodeTreeCount++];
		}

		pathnode_tree_t* build_node_tree(PathData* asset,
			unsigned short* node_indexes, unsigned int num_nodes)
		{
			if (num_nodes < 4)
			{
				const auto result = allocate_tree(asset);
				result->axis = -1;
				result->u.s.nodeCount = num_nodes;
				result->u.s.nodes = node_indexes;
				return result;
			}

			vec2_t maxs{};
			vec2_t mins{};

			const auto start_node = &asset->nodes[*node_indexes];
			maxs[0] = start_node->constant.vLocalOrigin[0];
			mins[0] = maxs[0];
			maxs[1] = start_node->constant.vLocalOrigin[1];
			mins[1] = maxs[1];

			for (auto i = 1u; i < num_nodes; i++)
			{
				for (auto axis = 0; axis < 2; axis++)
				{
					const auto node = &asset->nodes[node_indexes[i]];
					const auto value = node->constant.vLocalOrigin[axis];
					if (mins[axis] <= value)
					{
						if (value > maxs[axis])
						{
							maxs[axis] = value;
						}
					}
					else
					{
						mins[axis] = value;
					}
				}
			}

			const auto axis = (maxs[1] - mins[1]) > (maxs[0] - mins[0]);
			if ((maxs[axis] - mins[axis]) > 192.f)
			{
				const auto dist = (maxs[axis] + mins[axis]) * 0.5f;
				auto left = 0u;

				for (auto right = num_nodes - 1; ; --right)
				{
					while (dist > asset->nodes[node_indexes[left]].constant.vLocalOrigin[axis])
					{
						++left;
					}

					while (asset->nodes[node_indexes[right]].constant.vLocalOrigin[axis] > dist)
					{
						--right;
					}

					if (left >= right)
					{
						break;
					}

					const auto swap_node = node_indexes[left];
					node_indexes[left] = node_indexes[right];
					node_indexes[right] = swap_node;
					++left;
				}

				while (2 * left < num_nodes &&
					asset->nodes[node_indexes[left]].constant.vLocalOrigin[axis] == dist)
				{
					++left;
				}

				while (2 * left < num_nodes &&
					asset->nodes[node_indexes[left - 1]].constant.vLocalOrigin[axis] == dist)
				{
					--left;
				}

				const auto result = allocate_tree(asset);
				result->axis = axis;
				result->dist = dist;
				result->u.child[0] = build_node_tree(asset, node_indexes, left);
				result->u.child[1] = build_node_tree(asset, &node_indexes[left], num_nodes - left);
				return result;
			}
			else
			{
				const auto result = allocate_tree(asset);
				result->axis = -1;
				result->u.s.nodeCount = num_nodes;
				result->u.s.nodes = node_indexes;
				return result;
			}
		}


		PathData* parse_from_botwarfare(const std::string& path, 
			const std::string& name, zone_memory* mem)
		{
			auto file = filesystem::file(path);
			file.open("rb");

			if (!file.get_fp())
			{
				return nullptr;
			}

			ZONETOOL_INFO("Parsing botwarfare waypoints \"%s\"...", path.data());

			auto table = csv::parser(filesystem::get_file_path(path) + path);
			const auto asset = mem->allocate<PathData>();
			asset->name = mem->duplicate_string(name);

			if (table.get_num_rows() <= 0)
			{
				ZONETOOL_FATAL("No rows in csv");
			}

			const auto rows = table.get_rows();
			asset->nodeCount = std::atoi(rows[0]->fields[0]);
			asset->nodes = mem->allocate<pathnode_t>(asset->nodeCount);

			if (table.get_num_rows() < static_cast<int>(asset->nodeCount))
			{
				ZONETOOL_FATAL("Less than asset->nodeCount + 1 (%i) rows", asset->nodeCount);
			}

			for (auto i = 0u; i < asset->nodeCount; i++)
			{
				const auto row = rows[i + 1];
				const auto node = &asset->nodes[i];
				node->constant.type = 1;

				if (row->num_fields < 4)
				{
					ZONETOOL_FATAL("Not enough fields for node num %i (must be origin,links,type,angles,...)", i);
				}

				const auto origin_str = utils::string::split(row->fields[0], ' ');
				if (origin_str.size() == 3)
				{
					node->constant.vLocalOrigin[0] = static_cast<float>(std::atof(origin_str[0].data()));
					node->constant.vLocalOrigin[1] = static_cast<float>(std::atof(origin_str[1].data()));
					node->constant.vLocalOrigin[2] = static_cast<float>(std::atof(origin_str[2].data()));
				}

				if (waypoint_types.contains(row->fields[2]))
				{
					node->constant.type = waypoint_types[row->fields[2]];
				}

				const auto angles_str = utils::string::split(row->fields[3], ' ');
				if (angles_str.size() == 3)
				{
					node->constant.___u9.angles[0] = static_cast<float>(std::atof(angles_str[1].data()));
					node->constant.___u9.angles[1] = static_cast<float>(std::atof(angles_str[0].data()));
					node->constant.___u9.angles[2] = static_cast<float>(std::atof(angles_str[2].data()));
				}

				map_ents::add_entity_string("{\n");
				map_ents::add_entity_string("\"classname\" \"node_pathnode\"\n");
				map_ents::add_entity_string(utils::string::va("\"origin\" \"%f %f %f\"\n",
					node->constant.vLocalOrigin[0],
					node->constant.vLocalOrigin[1],
					node->constant.vLocalOrigin[2]
				));
				map_ents::add_entity_string(utils::string::va("\"angles\" \"%f %f %f\"\n", 
					node->constant.___u9.angles[0],
					node->constant.___u9.angles[1],
					node->constant.___u9.angles[2]
				));
				map_ents::add_entity_string("}\n");

				const auto links_str = utils::string::split(row->fields[1], ' ');
				node->constant.totalLinkCount = static_cast<unsigned short>(links_str.size());
				node->constant.Links = mem->allocate<pathlink_s>(links_str.size());
				for (auto o = 0; o < node->constant.totalLinkCount; o++)
				{
					const auto num = std::atoi(links_str[o].data());
					node->constant.Links[o].nodeNum = static_cast<unsigned short>(num);
				}
			}

			for (auto i = 0u; i < asset->nodeCount; i++)
			{
				const auto node = &asset->nodes[i];
				for (auto o = 0; o < node->constant.totalLinkCount; o++)
				{
					const auto linked_num = node->constant.Links[o].nodeNum;
					if (linked_num >= asset->nodeCount)
					{
						ZONETOOL_FATAL("Node link num out of bounds");
					}

					const auto linked = &asset->nodes[linked_num];
					node->constant.Links[o].negotiationLink = 1;
					node->constant.Links[o].fDist = 
						distance(node->constant.vLocalOrigin, linked->constant.vLocalOrigin);
				}
			}

			const auto node_indexes = mem->allocate<unsigned short>(asset->nodeCount);
			for (auto i = 0u; i < asset->nodeCount; i++)
			{
				node_indexes[i] = static_cast<unsigned short>(i);
			}

			asset->nodeTree = mem->allocate<pathnode_tree_t>(2 * asset->nodeCount);
			build_node_tree(asset, node_indexes, asset->nodeCount);

			return asset;
		}

	}

	PathData* path_data::parse(const std::string& name, zone_memory* mem)
	{
		if (const auto asset = this->parse_iw6(name, mem))
		{
			return asset;
		}
		return this->parse_h1(name, mem);
	}

	void path_data::init(const std::string& name, zone_memory* mem)
	{
		// The asset is named after the map (maps/mp/<map>.d3dbsp), not after the _path zone
		// carrying it, so take the name from the zone source as given.
		this->name_ = name;

		if (this->referenced())
		{
			this->asset_ = mem->allocate<PathData>();
			this->asset_->name = mem->duplicate_string(name);
			return;
		}

		this->asset_ = this->parse(name, mem);
		if (this->asset_)
		{
			return;
		}

		const auto map_name = "maps/"s + (filesystem::get_fastfile().substr(0, 3) == "mp_" ? "mp/" : "") + filesystem::get_fastfile() + ".d3dbsp";
		this->asset_ = parse_from_botwarfare(name, map_name, mem);
		if (!this->asset_)
		{
			ZONETOOL_FATAL("Could not parse aipaths \"%s\" (looked for .iw6aipaths, .aipaths and a Bot Warfare csv)", name.data());
		}
		this->name_ = map_name;
	}

	void path_data::prepare(zone_buffer* buf, zone_memory* mem)
	{
		auto* data = this->asset_;

#define WRITE_SCRIPT_STRING(__field__) \
		data->nodes[i].constant.__field__ = static_cast<scr_string_t>( \
			buf->write_scriptstring(this->get_script_string(&data->nodes[i].constant.__field__)));

		for (auto i = 0u; i < data->nodeCount; i++)
		{
			WRITE_SCRIPT_STRING(targetname);
			WRITE_SCRIPT_STRING(script_linkName);
			WRITE_SCRIPT_STRING(script_noteworthy);
			WRITE_SCRIPT_STRING(target);
			WRITE_SCRIPT_STRING(animscript);

			if (!data->parentIndexResolved)
			{
				WRITE_SCRIPT_STRING(parent.name);
			}
		}

#undef WRITE_SCRIPT_STRING
	}

	void path_data::load_depending(zone_base* zone)
	{
	}

	std::string path_data::name()
	{
		return this->name_;
	}

	std::int32_t path_data::type()
	{
		return ASSET_TYPE_PATHDATA;
	}

	namespace
	{
		void read_node_tree(zone_reader& reader, pathnode_tree_t* tree)
		{
			if (tree->axis < 0)
			{
				reader.read_array(tree->u.s.nodes, 1, tree->u.s.nodeCount);
				return;
			}

			for (auto& child : tree->u.child)
			{
				if (const auto child_tree = reader.read_single(child, 3))
				{
					read_node_tree(reader, child_tree);
				}
			}
		}

		void read_node_trees(zone_reader& reader, pathnode_tree_t*& field, const int count)
		{
			if (const auto trees = reader.read_array(field, 3, count))
			{
				for (auto i = 0; i < count; i++)
				{
					read_node_tree(reader, &trees[i]);
				}
			}
		}

		void read_node_script_strings(zone_reader& reader, pathnode_constant_t& node, const bool parent_index_resolved)
		{
			reader.read_script_string(node.targetname);
			reader.read_script_string(node.script_linkName);
			reader.read_script_string(node.script_noteworthy);
			reader.read_script_string(node.target);
			reader.read_script_string(node.animscript);
			if (!parent_index_resolved)
			{
				reader.read_script_string(node.parent.name);
			}
		}
	}

	void path_data::read(zone_reader& reader, PathData* asset)
	{
		reader.push_stream(XFILE_BLOCK_VIRTUAL);
		reader.read_string(asset->name);

		if (const auto nodes = reader.read_array(asset->nodes, 3, asset->nodeCount))
		{
			for (auto i = 0u; i < asset->nodeCount; i++)
			{
				read_node_script_strings(reader, nodes[i].constant, asset->parentIndexResolved);
				reader.read_array(nodes[i].constant.Links, 3, nodes[i].constant.totalLinkCount);
			}
		}

		reader.read_array(asset->pathVis, 0, asset->visBytes);
		read_node_trees(reader, asset->nodeTree, asset->nodeTreeCount);

		if (const auto groups = reader.read_array(asset->dynamicNodeGroups, 3, asset->dynamicNodeGroupCount))
		{
			for (auto i = 0; i < asset->dynamicNodeGroupCount; i++)
			{
				read_node_trees(reader, groups[i].nodeTree, groups[i].nodeTreeCount);
			}
		}

		reader.read_array(asset->pathExposure, 0, asset->exposureBytes);
		reader.read_array(asset->pathNoPeekVis, 0, asset->noPeekVisBytes);
		reader.read_array(asset->pathZones, 0, asset->zonesBytes);
		reader.read_array(asset->pathDynStates, 0, asset->dynStatesBytes);

		reader.pop_stream();
	}


	void path_data::write(zone_base* zone, zone_buffer* buf)
	{
		auto data = this->asset_;

		auto dest = buf->write(data);

		buf->push_stream(XFILE_BLOCK_VIRTUAL);

		dest->name = buf->write_str(this->name());

		if (data->nodes)
		{
			buf->align(3);
			auto* dest_nodes = buf->write(data->nodes, data->nodeCount);

			for (auto i = 0u; i < data->nodeCount; i++)
			{
				if (data->nodes[i].constant.Links)
				{
					buf->align(3);
					dest_nodes[i].constant.Links = buf->write(data->nodes[i].constant.Links, data->nodes[i].constant.totalLinkCount);
					buf->clear_pointer(&dest_nodes[i].constant.Links);
				}
			}

			buf->clear_pointer(&dest->nodes);
		}

		if (data->pathVis)
		{
			buf->align(0);
			buf->write(data->pathVis, data->visBytes);
			buf->clear_pointer(&dest->pathVis);
		}

		if (data->nodeTree)
		{
			buf->align(3);
			buf->insert_sub_buffer(data->nodeTree, data->nodeTreeCount);
			const auto dest_trees = buf->write(data->nodeTree, data->nodeTreeCount);

			for (auto i = 0; i < data->nodeTreeCount; i++)
			{
				write_node_tree(buf, &data->nodeTree[i], &dest_trees[i]);
			}

			buf->clear_pointer(&dest->nodeTree);
		}

		if (data->dynamicNodeGroups)
		{
			buf->align(3);
			const auto dest_groups = buf->write(data->dynamicNodeGroups, data->dynamicNodeGroupCount);

			for (auto i = 0; i < data->dynamicNodeGroupCount; i++)
			{
				if (data->dynamicNodeGroups[i].nodeTree)
				{
					buf->align(3);
					buf->insert_sub_buffer(data->dynamicNodeGroups[i].nodeTree, data->dynamicNodeGroups[i].nodeTreeCount);
					const auto dest_trees = buf->write(data->dynamicNodeGroups[i].nodeTree,
						data->dynamicNodeGroups[i].nodeTreeCount);
					for (auto o = 0; o < data->dynamicNodeGroups[i].nodeTreeCount; o++)
					{
						write_node_tree(buf, &data->dynamicNodeGroups[i].nodeTree[o], &dest_trees[o]);
					}
					buf->clear_pointer(&dest_groups[i].nodeTree);
				}
			}

			buf->clear_pointer(&dest->dynamicNodeGroups);
		}

		if (data->pathExposure)
		{
			buf->align(0);
			buf->write(data->pathExposure, data->exposureBytes);
			buf->clear_pointer(&dest->pathExposure);
		}

		if (data->pathNoPeekVis)
		{
			buf->align(0);
			buf->write(data->pathNoPeekVis, data->noPeekVisBytes);
			buf->clear_pointer(&dest->pathNoPeekVis);
		}

		if (data->pathZones)
		{
			buf->align(0);
			buf->write(data->pathZones, data->zonesBytes);
			buf->clear_pointer(&dest->pathZones);
		}

		if (data->pathDynStates)
		{
			buf->align(0);
			buf->write(data->pathDynStates, data->dynStatesBytes);
			buf->clear_pointer(&dest->pathDynStates);
		}

		buf->pop_stream();
	}

	namespace
	{
	// The .iw6aipaths record stream. string_of gives a node string field's text: the game's
	// string table for a loaded zone (dump), the parsed strings for a compiled one (compile).
	void dump_path_data(assetmanager::dumper& dumper, PathData* asset, const std::function<const char*(scr_string_t*)>& string_of)
	{
		dumper.dump_single(asset);
		dumper.dump_string(asset->name);

		dumper.dump_array(asset->nodes, asset->nodeCount);
		for (auto i = 0u; i < asset->nodeCount; i++)
		{
			dumper.dump_string(string_of(&asset->nodes[i].constant.targetname));
			dumper.dump_string(string_of(&asset->nodes[i].constant.script_linkName));
			dumper.dump_string(string_of(&asset->nodes[i].constant.script_noteworthy));
			dumper.dump_string(string_of(&asset->nodes[i].constant.target));
			dumper.dump_string(string_of(&asset->nodes[i].constant.animscript));

			if (!asset->parentIndexResolved)
			{
				dumper.dump_string(string_of(&asset->nodes[i].constant.parent.name));
			}

			dumper.dump_array(asset->nodes[i].constant.Links, asset->nodes[i].constant.totalLinkCount);
		}

		dumper.dump_array(asset->pathVis, asset->visBytes);

		dumper.dump_array(asset->nodeTree, asset->nodeTreeCount);
		for (auto i = 0; i < asset->nodeTreeCount; i++)
		{
			dump_node_tree(dumper, &asset->nodeTree[i]);
		}

		dumper.dump_array(asset->dynamicNodeGroups, asset->dynamicNodeGroupCount);
		for (auto i = 0; i < asset->dynamicNodeGroupCount; i++)
		{
			dumper.dump_array(asset->dynamicNodeGroups[i].nodeTree,
				asset->dynamicNodeGroups[i].nodeTreeCount);
			for (auto o = 0; o < asset->dynamicNodeGroups[i].nodeTreeCount; o++)
			{
				dump_node_tree(dumper, &asset->dynamicNodeGroups[i].nodeTree[o]);
			}
		}

		dumper.dump_array(asset->pathExposure, asset->exposureBytes);
		dumper.dump_array(asset->pathNoPeekVis, asset->noPeekVisBytes);
		dumper.dump_array(asset->pathZones, asset->zonesBytes);
		dumper.dump_array(asset->pathDynStates, asset->dynStatesBytes);
	}

	// The spawn points of a <map>.d3dbsp.ents.spawnList.json: every object with a 3-number
	// "origin", wherever it sits (named by its "name", the spawn classname).
	void collect_spawns(const json& node, std::vector<path_build::point>& out)
	{
		if (node.is_object())
		{
			const auto origin = node.find("origin");
			if (origin != node.end() && origin->is_array() && origin->size() == 3 &&
				(*origin)[0].is_number() && (*origin)[1].is_number() && (*origin)[2].is_number())
			{
				const auto name = node.find("name");
				out.push_back({name != node.end() && name->is_string() ? name->get<std::string>() : "spawn",
					{(*origin)[0].get<double>(), (*origin)[1].get<double>(), (*origin)[2].get<double>()}});
			}
			for (const auto& item : node.items())
			{
				if (item.value().is_structured())
				{
					collect_spawns(item.value(), out);
				}
			}
		}
		else if (node.is_array())
		{
			for (const auto& item : node)
			{
				collect_spawns(item, out);
			}
		}
	}

	// node_* entities in a .ents text (Ghosts' key for classname is 97); -1 when it cannot be read
	std::int64_t count_node_entities(const std::string& path)
	{
		std::string text;
		if (!utils::io::read_file(path, &text))
		{
			return -1;
		}

		std::int64_t count = 0;
		std::size_t at = 0;
		while (at < text.size())
		{
			auto end = text.find('\n', at);
			if (end == std::string::npos)
			{
				end = text.size();
			}
			auto line = std::string_view(text).substr(at, end - at);
			while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
			{
				line.remove_prefix(1);
			}
			if (line.starts_with("97 \"node_") || line.starts_with("\"classname\" \"node_") ||
				line.starts_with("0 \"classname\" \"node_"))
			{
				count++;
			}
			at = end + 1;
		}
		return count;
	}
	}

	void path_data::dump(PathData* asset)
	{
		const auto path = asset->name + ".iw6aipaths"s;

		assetmanager::dumper dumper;
		if (!dumper.open(path))
		{
			return;
		}

		dump_path_data(dumper, asset, [](scr_string_t* field)
		{
			return SL_ConvertToString(*field);
		});
		dumper.close();
	}

	// 2026-10-08. The strategy layer is compiled once, by this, into the .iw6aipaths a _path
	// zone build then serialises unchanged (parse() prefers .iw6aipaths): the build stays a
	// pure serialiser, and the compiled file is there to inspect. make-path-zone.ps1 runs it.
	//
	// The graph comes from <input>.aipaths (MW3's PathData, H1 layout: the 29 ports), else from
	// <input>.wps.gsc (Bot Warfare's waypoints over the map's collision, path_build.hpp: the
	// seven Face Off maps), else from <input>.iw6aipaths (this command's own earlier output, or
	// a stock dump). Next to output it also writes <base>.paths.json (counts, the node order hash
	// and where the engine's nearest-node search finds a node for every spawn and objective), and
	// for a Bot Warfare graph <base>.ents.nodes, the node_* entities the map zone must carry
	// (fix-mapents.py splices them in); <base> is output without .iw6aipaths.
	//
	// The collision map next to the ents (<map>.d3dbsp.colmap) is loaded for every map: a Bot
	// Warfare graph is built over it, the coverage check traces it, and (S4, 2026-10-08) the
	// strategy layer traces the zone rows, no-peek rows, sky bits and crouch / prone exposure
	// against it. The compile takes 0.05-0.25 s per map (the traced parts 5-80 ms on 16 threads);
	// the zonetool process around it about 5 s, nearly all of it start-up.
	bool path_data::compile(const std::string& map, const std::string& input, const std::string& output,
		const std::string& spawn_list, const std::string& ents)
	{
		const auto compile_started = std::chrono::steady_clock::now();
		zone_memory mem(256ull * 1024ull * 1024ull);
		path_data paths;

		const auto base = output.ends_with(".iw6aipaths") ? output.substr(0, output.size() - 11) : output;
		// the H1 source when there is one: a compiled .iw6aipaths next to it is this command's
		// own earlier output; likewise the Bot Warfare source
		const auto from_h1 = std::filesystem::exists(input + ".aipaths");
		const auto from_bw = !from_h1 && std::filesystem::exists(input + ".wps.gsc");
		const auto source = input + (from_h1 ? ".aipaths" : from_bw ? ".wps.gsc" : ".iw6aipaths");

		// what the graph must reach, and the collision map next to the staged entities
		path_build::targets goals{};
		if (!spawn_list.empty())
		{
			std::string text;
			if (!utils::io::read_file(spawn_list, &text))
			{
				ZONETOOL_WARNING("compilepaths %s: no %s, traffic stays 0", map.data(), spawn_list.data());
			}
			else
			{
				try
				{
					collect_spawns(json::parse(text), goals.spawns);
				}
				catch (const std::exception& ex)
				{
					ZONETOOL_ERROR("compilepaths %s: %s: %s", map.data(), spawn_list.data(), ex.what());
					return false;
				}
			}
		}
		if (!ents.empty() && !path_build::read_entity_targets(ents, &goals))
		{
			ZONETOOL_WARNING("compilepaths %s: no %s, objectives and Domination flags not checked", map.data(), ents.data());
		}

		std::unique_ptr<cm_trace::world> world;
		const auto colmap = ents.ends_with(".ents") ? ents.substr(0, ents.size() - 5) + ".colmap" : std::string();
		if (!colmap.empty() && std::filesystem::exists(colmap))
		{
			std::string error;
			world = cm_trace::world::load(colmap, &error);
			if (!world)
			{
				ZONETOOL_ERROR("compilepaths %s: %s", map.data(), error.data());
				return false;
			}
		}

		PathData* asset = nullptr;
		json build_report;
		if (from_bw)
		{
			if (!world)
			{
				ZONETOOL_ERROR("compilepaths %s: a Bot Warfare graph needs the collision map, and %s is not there", map.data(),
					colmap.empty() ? "<map>.d3dbsp.colmap" : colmap.data());
				return false;
			}
			std::vector<path_build::waypoint> waypoints;
			std::string error;
			if (!path_build::read_botwarfare(source, &waypoints, &error))
			{
				ZONETOOL_ERROR("compilepaths %s: %s", map.data(), error.data());
				return false;
			}
			path_build::result built{};
			if (!path_build::build(map, waypoints, *world, goals, &mem, &built, &error))
			{
				ZONETOOL_ERROR("compilepaths %s: %s", map.data(), error.data());
				return false;
			}
			asset = built.asset;
			build_report = std::move(built.report);
			for (auto i = 0u; i < asset->nodeCount; i++)
			{
				const auto& text = built.strings[i];
				auto& c = asset->nodes[i].constant;
				if (!text.targetname.empty()) paths.add_script_string(&c.targetname, mem.duplicate_string(text.targetname));
				if (!text.target.empty()) paths.add_script_string(&c.target, mem.duplicate_string(text.target));
				if (!text.animscript.empty()) paths.add_script_string(&c.animscript, mem.duplicate_string(text.animscript));
			}
		}
		else
		{
			try
			{
				asset = from_h1 ? paths.parse_h1(input, &mem, false) : paths.parse_iw6(input, &mem, false);
			}
			catch (const std::exception& ex)
			{
				ZONETOOL_ERROR("compilepaths %s: %s: %s", map.data(), source.data(), ex.what());
				return false;
			}
			if (!asset)
			{
				ZONETOOL_ERROR("compilepaths %s: none of %s.aipaths, %s.wps.gsc, %s.iw6aipaths", map.data(), input.data(), input.data(), input.data());
				return false;
			}
			asset->name = mem.duplicate_string("maps/mp/" + map + ".d3dbsp");

			std::string error;
			unsigned int removed = 0;
			if (!path_strategy::strip(asset, &mem, &removed, &error))
			{
				ZONETOOL_ERROR("compilepaths %s: %s", map.data(), error.data());
				return false;
			}
			if (removed)
			{
				ZONETOOL_INFO("compilepaths %s: the input had %u zone nodes; dropped them and their layers to build new ones", map.data(), removed);
			}

			// SP_PathNode takes nodes[count++] for every node_* entity and the zone spawner then
			// initialises nodes[count++] per zone with no bound: once there are zone nodes, an
			// entity count other than the regular node count corrupts the heap or leaves zone
			// nodes uninitialised (validate-map.py [paths] checks the built zone the same way).
			// A Bot Warfare graph brings its own entities, so only the MW3 graphs are checked.
			if (!ents.empty())
			{
				const auto count = count_node_entities(ents);
				if (count < 0)
				{
					ZONETOOL_WARNING("compilepaths %s: no %s, node_* entity count not checked", map.data(), ents.data());
				}
				else if (count != static_cast<std::int64_t>(asset->nodeCount))
				{
					ZONETOOL_ERROR("compilepaths %s: %s has %lld node_* entities for %u regular path nodes; with zone nodes the engine would %s - not compiled",
						map.data(), ents.data(), count, asset->nodeCount,
						count > static_cast<std::int64_t>(asset->nodeCount) ? "write zone nodes past the end of the node array" : "leave zone nodes uninitialised");
					return false;
				}
			}
		}

		std::vector<std::array<double, 3>> spawns;
		for (const auto& s : goals.spawns)
		{
			spawns.push_back(s.origin);
		}

		// 2026-10-08 (S4): with the collision map the strategy layer also traces the zone rows,
		// no-peek rows, sky bits and crouch / prone exposure; every staged port and Face Off map
		// has one (the colmap next to the ents), so missing it is worth a warning
		if (!world)
		{
			ZONETOOL_WARNING("compilepaths %s: no collision map %s: sky bits stay 0 (no outdoor zone for Vanguard / ODIN bots), no no-peek rows, crouch / prone exposure copies stand",
				map.data(), colmap.empty() ? "<map>.d3dbsp.colmap" : colmap.data());
		}

		std::string error;
		const auto* regular_nodes = asset->nodes;
		const auto regular = asset->nodeCount;
		path_strategy::report report{};
		const auto strategy_started = std::chrono::steady_clock::now();
		if (!path_strategy::build(asset, spawns, world.get(), &mem, &report, &error))
		{
			ZONETOOL_ERROR("compilepaths %s: %s", map.data(), error.data());
			return false;
		}
		const auto strategy_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - strategy_started).count();
		paths.relocate_script_strings(regular_nodes, regular, asset->nodes);

		assetmanager::dumper dumper;
		if (!dumper.open(output, false))
		{
			ZONETOOL_ERROR("compilepaths %s: cannot write %s", map.data(), output.data());
			return false;
		}
		dump_path_data(dumper, asset, [&paths](scr_string_t* field)
		{
			return paths.get_script_string(field);
		});
		dumper.close();

		// the node order the map zone's node_* entities must follow, and where the engine's
		// nearest-node search finds a node for each spawn and objective
		const auto hash = path_build::order_hash(asset, regular);
		const auto hash_text = std::string(utils::string::va("%016llx", hash));
		const auto cover = path_build::coverage(asset, regular, world.get(), goals);

		if (from_bw)
		{
			std::vector<path_build::node_strings> strings(regular);
			for (auto i = 0u; i < regular; i++)
			{
				auto& c = asset->nodes[i].constant;
				const auto* targetname = paths.get_script_string(&c.targetname);
				const auto* target = paths.get_script_string(&c.target);
				const auto* animscript = paths.get_script_string(&c.animscript);
				strings[i] = {targetname ? targetname : "", target ? target : "", animscript ? animscript : ""};
			}
			const auto fragment = base + ".ents.nodes";
			if (!utils::io::write_file(fragment, path_build::entity_fragment(map, asset, regular, strings)))
			{
				ZONETOOL_ERROR("compilepaths %s: cannot write %s", map.data(), fragment.data());
				return false;
			}
		}

		auto sizes = report.zone_sizes;
		std::sort(sizes.begin(), sizes.end());
		const auto compile_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - compile_started).count();
		json summary = {
			{"map", map}, {"source", source}, {"compiled", "x64-zt -compilepaths (2026-10-08, traced layer S4)"},
			{"regular_nodes", regular}, {"nodes", asset->nodeCount}, {"zones", report.zones}, {"order_hash", hash_text},
			{"entity_fragment", from_bw ? base + ".ents.nodes" : ""},
			{"zone_sizes", {{"min", sizes.front()}, {"median", sizes[sizes.size() / 2]}, {"max", sizes.back()}}},
			{"zone_links", report.zone_links}, {"vis_pairs", report.vis_pairs}, {"traffic_zero", report.traffic_zero},
			{"traced", {
				{"collision", report.traced}, {"nopeek_rows", report.nopeek_rows}, {"sky_nodes", report.sky_nodes},
				{"outdoor_zones", report.outdoor_zones}, {"ms", report.trace_ms},
			}},
			{"ms", {{"strategy", strategy_ms}, {"compile", compile_ms}}},
			{"coverage", cover},
		};
		if (from_bw)
		{
			summary["graph"] = build_report;
		}
		if (!utils::io::write_file(base + ".paths.json", summary.dump(1, '\t')))
		{
			ZONETOOL_ERROR("compilepaths %s: cannot write %s.paths.json", map.data(), base.data());
			return false;
		}

		if (from_bw)
		{
			const auto& g = build_report;
			ZONETOOL_INFO("compilepaths %s: Bot Warfare graph: %u waypoints, %u links -> %u regular nodes (%u densified, %u traversal, %u anchor), %s traversals",
				map.data(), g["waypoints"]["count"].get<unsigned int>(), g["bw_links"]["pairs"].get<unsigned int>(), regular,
				g["nodes"]["densify"].get<unsigned int>(), g["nodes"]["traversal"].get<unsigned int>(), g["nodes"]["anchor"].get<unsigned int>(),
				g["traversals"].dump().data());
		}
		ZONETOOL_INFO("compilepaths %s: %u regular nodes -> %u zones (nodes per zone %u / %u / %u min / median / max, small-zone merge %u, %u nodes without a zone), %u zone links",
			map.data(), report.regular_nodes, report.zones, sizes.front(), sizes[sizes.size() / 2], sizes.back(), report.min_zone_size,
			report.no_zone, report.zone_links);
		ZONETOOL_INFO("compilepaths %s: pathVis %d bytes (%u visible pairs), exposure %d bytes, traffic from %u spawn points on %u nodes (%u of %u regular nodes at 0)",
			map.data(), asset->visBytes, report.vis_pairs, asset->exposureBytes, report.spawn_points, report.spawn_nodes,
			report.traffic_zero, report.regular_nodes);
		if (report.traced)
		{
			ZONETOOL_INFO("compilepaths %s: traced: %u no-peek rows (%d bytes), sky on %u of %u regular nodes, %u of %u zones outdoors (indoor share under %.2f), crouch / prone exposure; %.0f ms (strategy layer %.0f ms, compile %.0f ms)",
				map.data(), report.nopeek_rows, asset->noPeekVisBytes, report.sky_nodes, report.regular_nodes, report.outdoor_zones,
				report.zones, path_strategy::kOutdoorIndoorShare, report.trace_ms, strategy_ms, compile_ms);
		}
		ZONETOOL_INFO("compilepaths %s: coverage: %u of the spawns and objectives have no node within %.0f units in sight%s",
			map.data(), cover["failed"].get<unsigned int>(), cover["radius"].get<double>(), world ? "" : " (no collision map: distance only)");
		ZONETOOL_INFO("compilepaths %s: wrote %s (%u nodes, order hash %s, from %s)", map.data(), output.data(), asset->nodeCount,
			hash_text.data(), source.data());
		return true;
	}
}
