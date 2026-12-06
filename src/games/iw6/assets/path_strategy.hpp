#pragma once
#include "../iw6.hpp"
#include "cm_trace.hpp"

#include <array>

// IW6 PathData strategy layer (2026-10-08): what Ghosts' bots read besides the node graph -
// zones (one type-0 zone node per zone, appended after the regular nodes, plus one zone byte
// per node), and the 33-byte exposure record per node (stand / crouch / prone sight distance
// per 45-degree sector, traffic-weighted exposure, the traffic byte) with its sky bitfield.
// IW computed these offline (the ship exe has no path compiler); MW3's PathData has none of
// them. Zones, traffic and the graph part come from the node graph and pathVis; with the map's
// collision (cm_trace.hpp, 2026-10-08 S4) the rest is traced as IW's data shows it was: the
// zone nodes' visibility rows, no-peek rows for corner nodes, sky bits, crouch and prone
// exposure. Without collision sky bits stay 0, crouch / prone copy stand and there are no
// no-peek rows (the layer as first compiled). No transition (0x100) zones either way.

namespace zonetool::iw6::path_strategy
{
	// 2026-10-08 (S4). Heights above the node origin for the traced parts, calibrated on the 7
	// stock maps with native path dumps by -pathselftest (path_selftest.cpp), which runs these
	// functions on IW's own nodes, pathVis and no-peek rows and compares with IW's records:
	//   - crouch: exact on 98.34-99.89% of IW's block 1 entries (mean 99.35%) at 42, against
	//     97.3% at 40 and 44, 99.0% at 41 / 43 - a sharp peak, so 42 is what IW used;
	//   - prone: 97.25-99.94% (mean 99.05%) at 18, against 98.4% at 17.5 / 18.5, 96.5% at 20;
	//     prone <= crouch then holds on 99.32-99.89% of entries, IW's own 99.33-99.88%;
	//   - sky: the vertical ray agrees with IW's bits on 84.9-96.7% of the regular nodes. Four
	//     more rays at 45 degrees agree better (87.6-99.0%) and never miss one of IW's outdoor
	//     zones, but call indoor nodes outdoors more often (precision 0.86-0.99 against the
	//     vertical ray's 0.91-0.99, lower on 6 of the 7 maps). A wrong "outdoors" sends a care
	//     package or an air turret under a roof, a missed one only leaves bots fewer spots, so
	//     the compile uses the vertical ray.
	struct trace_settings
	{
		double eye = 64.0;          // zone rows and no-peek rows: eye point to eye point (as pathVis)
		double crouch = 42.0;       // exposure block 1: from this height to the target's eye point
		double prone = 18.0;        // exposure block 2
		double sky = 64.0;          // the sky ray starts this far up
		double sky_tilt = 0.0;      // 0: the vertical ray; > 0: four more rays this far from vertical
	};

	struct report
	{
		unsigned int regular_nodes{};
		unsigned int zones{};
		unsigned int no_zone{};                 // regular nodes left without a zone (isolated)
		unsigned int min_zone_size{};           // small-zone merge size that kept zoneCount <= 254
		std::vector<unsigned int> zone_sizes{};
		unsigned int zone_links{};
		unsigned int spawn_points{};
		unsigned int spawn_nodes{};             // distinct nodes the spawn points snap to
		unsigned int traffic_zero{};            // regular nodes with traffic 0
		unsigned int vis_pairs{};               // visible pairs in the whole triangle, zone rows included
		// the traced parts (S4); traced false when there was no collision map
		bool traced{};
		unsigned int nopeek_rows{};             // corner nodes (COVER_LEFT / RIGHT) given a row
		unsigned int sky_nodes{};               // regular nodes with the sky bit
		unsigned int outdoor_zones{};           // zones under kOutdoorIndoorShare indoor (level.outside_zones)
		double trace_ms{};
	};

	// level.outside_zones (_bots_ks_remote_vehicle.gsc:79-95): zones whose indoor share
	// (BotZoneGetIndoorPercent, 0x14037EEC0) is under this
	constexpr double kOutdoorIndoorShare = 0.25;

	// Back to the regular graph: drops an input's zone nodes and every layer build() writes
	// (a native dump, or a file this pass already compiled), and its no-peek rows and dynamic
	// states. Returns false with *error set when the input is not a graph build() can take.
	bool strip(PathData* asset, zone_memory* mem, unsigned int* removed_zone_nodes, std::string* error);

	// Appends the zone nodes and writes pathVis (rows for the zone nodes appended to the
	// triangle), pathExposure, pathZones and, with world, pathNoPeekVis. asset->nodes is
	// replaced by a larger array whose first nodeCount entries are byte copies of the old ones.
	// spawns: the map's spawn points (traffic is spawn-to-spawn betweenness). world: the map's
	// collision, or nullptr for the untraced layer. Returns false with the asset untouched and
	// *error set when a limit fails.
	bool build(PathData* asset, const std::vector<std::array<double, 3>>& spawns, const cm_trace::world* world,
		zone_memory* mem, report* out, std::string* error, const trace_settings& settings = {});

	// --- the pieces build() uses, shared with -pathselftest, which runs them on IW's own data ---

	// the node types IW gives no-peek rows: COVER_RIGHT and COVER_LEFT (all 7 stock maps)
	bool is_corner(std::uint16_t type);

	// n * n bytes, [i * n + j] = 1 when Path_NodesVisible(i, j) (0x14037D680) reads the packed
	// triangle tri over n nodes as visible; the diagonal is set (a node sees itself)
	std::vector<std::uint8_t> triangle_matrix(const unsigned char* tri, std::size_t n);

	// what the engine's no-peek query (0x14037D7F0) answers instead: node a's row at b when a has
	// one, else b's row at a, else the matrix as it was. nopeek is a pathNoPeekVis block (s16 row
	// index per node, then rows of n/8 + 1 bytes); does nothing when it is null or short.
	void apply_nopeek(std::vector<std::uint8_t>& matrix, std::size_t n, const unsigned char* nopeek, std::size_t bytes);

	// a pathNoPeekVis block over nodes[0..n): the row index of every node (-1 but for corner
	// nodes, numbered in node order), then per corner node n bits: its own bit set, bit j when
	// the sight ray from its eye point reaches node j's (zone nodes included) - IW's rows, traced
	// from the node itself, without the peek-out IW's pathVis has for corners. With no corner
	// node it is the index alone, all -1 (as favela_iw6 ships it).
	std::vector<unsigned char> trace_nopeek(const pathnode_t* nodes, std::size_t n, const cm_trace::world& world,
		const trace_settings& settings, unsigned int* rows = nullptr);

	// ceil(n/8) bytes, bit i set when node i is outdoors (cm_trace::world::sky from its sky height)
	std::vector<unsigned char> trace_sky(const pathnode_t* nodes, std::size_t n, const cm_trace::world& world,
		const trace_settings& settings);

	// the 33-byte exposure records of nodes[0..n) into records (n * 33 bytes). visible: the
	// n * n matrix exposure counts as seen (apply_nopeek's - IW's stand block uses the engine's
	// no-peek rule); traffic: byte 32 per node (also weights block 3). With world, blocks 1 and
	// 2 keep the targets also reached from the crouch / prone height; without, they copy stand.
	void exposure(const pathnode_t* nodes, std::size_t n, const std::vector<std::uint8_t>& visible,
		const std::vector<std::uint8_t>& traffic, const cm_trace::world* world, const trace_settings& settings,
		unsigned char* records);

	// per zone, the share of its regular members (nodes[0..r) with that zone byte) without the
	// sky bit, as BotZoneGetIndoorPercent computes it (0x14037EEC0: regular nodes only, every
	// node indoors when sky is null); -1 for a zone without members
	std::vector<double> indoor_share(const unsigned char* zones, std::size_t r, unsigned int zone_count,
		const unsigned char* sky);
}
