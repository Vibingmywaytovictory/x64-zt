#pragma once
#include "../iw6.hpp"
#include "cm_trace.hpp"

#include <array>
#include <optional>

// Bot navigation of the ported MW3 maps needs the Bot Warfare waypoints (IW5 mod by ineedbots) on top
// of the MW3 Survival-mode paths. The face-off (_ss) maps have no vanilla AI paths at all, so their
// graph comes entirely from Bot Warfare waypoints.
//
// 2026-10-08. Bot navigation for maps with no IW path data: the seven MW3 Face Off maps have
// none (MW3 compiled PathData only for the maps Special Ops Survival also used, and the Face
// Off entity strings hold 3-21 placeholder nodes). The graph comes from Bot Warfare's
// waypoints - IW5 Bot Warfare by ineedbots, https://github.com/ineedbots/iw5_bot_warfare,
// copied into map-porting\data\botwarfare with credit - which sit in the ported maps' world
// frame as they are (median height difference -0.5 units against MW3's own nodes on the 29
// maps that have both). Everything the engine needs beyond the waypoints is derived from the
// staged collision map with the tracer (cm_trace.hpp): floors, which links a player can walk,
// which need a traversal (and which kind, by height and by what the walk ran into), ladders,
// densified links, anchor nodes where Bot Warfare skips a spawn room or an objective, node
// headroom (stance flags), node-to-node sight (pathVis) and the kd-tree. The strategy layer
// (zones, exposure, traffic) is then the same pass the 29 ports get (path_strategy.hpp).
//
// The engine spawns one path node per node_* entity of the map's entity string and indexes
// zone nodes after them with no bound (SP_PathNode 0x140379190, zone spawner 0x14037DE80):
// the main zone must carry exactly as many node_* entities as the PathData has regular nodes,
// so this also writes the entity fragment fix-mapents.py swaps in, stamped with the node count
// and a hash of the node order that validate-map.py compares across the two built zones.

namespace zonetool::iw6::path_build
{
	using vec3 = cm_trace::vec3;

	struct waypoint
	{
		vec3 origin{};                  // a player's origin when it was placed: feet level
		std::string type;               // stand, crouch, prone, climb, claymore, grenade, javelin, tube
		std::vector<int> children;      // directed; the editor always links both ways
		std::optional<vec3> angles;     // pitch, yaw, roll as the player looked when placing it
	};

	// A Bot Warfare waypoint script (scripts\mp\<map>\wps_<name>.gsc: waypoints[i].origin / type /
	// children[k] / angles assignments). MW2-style .childCount lines are ignored and a missing
	// type is "crouch", as Bot Warfare's own loader does (_bot_utility.gsc:1337-1340).
	bool read_botwarfare(const std::string& path, std::vector<waypoint>* out, std::string* error);

	struct point
	{
		std::string name;
		vec3 origin{};
	};

	struct flag_volume
	{
		std::string label;
		vec3 origin{};
		double radius{};
	};

	// what the graph has to reach: the spawn points (spawnList.json), the objectives of the
	// entity string (Domination flags, bomb sites and pickups, CTF bases, HQ radios) and the
	// Domination flag triggers (bots take their goal nodes from inside them)
	struct targets
	{
		std::vector<point> spawns;
		std::vector<point> objectives;
		std::vector<flag_volume> flags;
	};

	// objectives and Domination flags from a .ents text (IW5 literal keys, Ghosts' numeric ids or
	// the 0 "key" "value" form); false when it cannot be read
	bool read_entity_targets(const std::string& path, targets* out);

	struct node_strings
	{
		std::string targetname;
		std::string target;
		std::string animscript;
	};

	struct result
	{
		PathData* asset{};                 // regular nodes, links, pathVis, kd-tree; no strategy layer
		std::vector<node_strings> strings; // per node
		json report;
	};

	// The graph for map from Bot Warfare's waypoints over the map's collision; false with
	// *error set when no usable graph comes out.
	bool build(const std::string& map, const std::vector<waypoint>& waypoints, const cm_trace::world& world,
		const targets& goals, zone_memory* mem, result* out, std::string* error);

	// FNV-1a 64 over each regular node's type (u16) and origin (3 x f32), in order: what the
	// node_* entities of the main zone must stay in step with
	std::uint64_t order_hash(const PathData* asset, unsigned int regular);

	// The node_* entity fragment for fix-mapents.py: one block per regular node in order (IW5
	// literal keys, which fix-mapents converts with the rest), the first one stamped.
	std::string entity_fragment(const std::string& map, const PathData* asset, unsigned int regular,
		const std::vector<node_strings>& strings);

	// Where the engine's nearest-node search finds a node for each target: the nearest regular
	// node within 192 units (GetZoneNearest's radius) that a trace reaches. world may be null
	// (distances only).
	json coverage(const PathData* asset, unsigned int regular, const cm_trace::world* world, const targets& goals);
}
