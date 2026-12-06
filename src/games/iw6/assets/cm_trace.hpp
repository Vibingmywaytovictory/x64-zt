#pragma once
#include "../iw6.hpp"

#include <array>
#include <optional>

// 2026-10-08. A collision tracer over a map's clipMap_t (the .colmap x64-zt parses), for the
// parts of IW6 PathData that IW's offline path compiler computed from collision and MW3's
// PathData does not carry: node-to-node sight (pathVis for graphs built from other sources),
// sky exposure (the sky bits after the exposure records), floor and headroom probes.
//
// What is traced: the world's brushes (brushBounds as the six axial sides plus the non-axial
// sides' planes; contents brushContents, surface flags from the entering side's ClipMaterial)
// and terrain triangles (the partitions under the leaf CollisionAabbTrees, contents and surface
// flags from the leaf's ClipMaterial) - by default only what the BSP leafs reach, not the brush
// entities (see world()). Static models are not traced: the colmap only holds their bounds,
// their collision is in the XModels. The engine's own CM_* trace code is not reachable from
// x64-zt (no symbols, encrypted .text), so this is a plain ray caster over a bounding volume
// hierarchy, checked against IW's own data by -pathselftest (iw6/assets/path_selftest.cpp).
// Measured there on the 7 stock maps with native path dumps (chasm, dome_ns, favela_iw6, frag,
// prisonbreak, strikezone, warhawk): sight between node eye points (+64) agrees with pathVis on
// 99.63-99.99% of the pairs without a corner node and with the no-peek rows on 99.49-100%;
// the vertical sky ray agrees with the sky bits on 84.9-96.7% (static-model roofs, see sky()).
// A whole map - read, hierarchy, every node pair - takes 0.1-0.3 s on 16 threads.
//
// All queries are const and keep no state, so one world serves any number of threads.

namespace zonetool::iw6::cm_trace
{
	using vec3 = std::array<double, 3>;

	// brush / ClipMaterial contents bits used by the path data
	constexpr int contents_solid = 0x1;
	constexpr int contents_sky = 0x800;
	constexpr int contents_ai_nosight = 0x1000;
	constexpr int contents_playerclip = 0x10000;
	constexpr int contents_mantle = 0x1000000;

	// What blocks a bot's sight: solid and AI no-sight (0x1001). With the world's collision
	// only, this matches IW's pathVis on 99.63-99.99% of the non-corner pairs; solid alone
	// (0x1) drops to 82.8-97.2%: IW's compile did stop at the world's no-sight brushes.
	constexpr int mask_sight = contents_solid | contents_ai_nosight;
	// what a player stands on / is stopped by
	constexpr int mask_floor = contents_solid | contents_playerclip;
	// an upward ray is outdoors when it hits nothing or sky first
	constexpr int mask_sky = contents_solid | contents_sky;

	enum class primitive : std::uint8_t
	{
		none,
		brush,
		triangle,
	};

	struct trace_result
	{
		bool hit{};
		double fraction{1.0};    // along start -> end, 1 when nothing was hit
		vec3 position{};         // start + fraction * (end - start)
		vec3 normal{};           // of the surface entered; zero when the start is inside a brush
		int contents{};          // brush contents, or the triangle's material contents
		int surface_flags{};
		int material{-1};        // ClipMaterial index, -1 when unknown (start inside a brush)
		primitive kind{primitive::none};
		unsigned int index{};    // brush index in the colmap, or terrain triangle index (in the tracer)
		int model{};             // 0 = world, k = cmodels[k] (only with submodels traced)
		bool start_solid{};      // started more than 0.01 units inside a brush with a matching contents
	};

	struct world_info
	{
		unsigned int materials{};
		unsigned int brushes{};                  // traced
		unsigned int brushes_in_colmap{};
		unsigned int brushes_submodel{};         // brushes of cmodels[1..] (doors, movers, sight-line toggles)
		unsigned int brushes_unreached{};        // in no leaf's brush tree: the engine never traces them
		unsigned int brush_planes{};             // non-axial sides of the traced brushes
		unsigned int brushes_without_sides{};    // traced as their bounds alone
		unsigned int brushes_bad_sides{};        // sides not a run of info.brushsides: traced as their bounds (0 on every map so far)
		unsigned int triangles{};                // traced terrain triangles
		unsigned int triangles_in_colmap{};
		unsigned int triangles_submodel{};
		unsigned int triangles_skipped{};        // in no leaf aabb tree, degenerate, or an index out of range
		unsigned int submodels{};                // cmodels[1..]
		unsigned int static_models{};            // present in the colmap, not traced
		unsigned int bvh_nodes{};
		unsigned int bvh_depth{};
		double build_ms{};
	};

	class world
	{
	public:
		// Parses a .colmap (as dumpzone writes it, or as a port stages it) from an explicit
		// path - relative to the working directory or absolute, no fastfile search paths - and
		// builds the tracer. nullptr with *error set when it cannot be read.
		static std::unique_ptr<world> load(const std::string& colmap_path, std::string* error, bool submodels = false);

		// Copies what it needs; clip can be freed afterwards. submodels: also trace the brushes
		// and terrain of cmodels[1..] - the map's brush entities (doors, movers, the sight-line
		// volumes the game toggles at run time). IW's static path data leaves them out: on
		// favela_iw6 and warhawk the brushes of one such entity (nosight_noclip, contents
		// 0x8001040) cut 7,400-7,700 pairs pathVis has as visible, and the agreement drops from
		// 99.97-99.99% to 99.1-99.3%.
		explicit world(const clipMap_t* clip, bool submodels = false);

		// true when nothing with mask lies between start and end (both points excluded by
		// a hundredth of a unit, so a ray ending on a floor is not blocked by it)
		bool sight(const vec3& start, const vec3& end, int mask = mask_sight) const;

		// the first surface with mask along start -> end
		trace_result first_hit(const vec3& start, const vec3& end, int mask) const;

		// height of the first surface with mask below point (the ray starts a quarter unit above
		// it, so a point on a floor or terrain gets that floor), within max_drop; nullopt when
		// there is none (a hole, a static-model floor, outside the map) or point is inside a
		// brush. From 32 units above IW's nodes it lands within 1 unit of the node on 68-93% of
		// them and within 8 units on 97-99.8% (median gap 0.6) on the 7 stock maps.
		std::optional<double> floor(const vec3& point, double max_drop = 256.0, int mask = mask_floor) const;

		// free height above point, up to max_up; the ray starts a quarter unit above point, so
		// the floor point stands on does not count. first_hit() itself has no such lift: a ray
		// starting exactly on a terrain triangle may or may not hit it.
		double clearance(const vec3& point, double max_up = 128.0, int mask = mask_floor) const;

		// outdoors: an upward ray from point hits nothing with mask_sky, or sky contents first.
		// tilt > 0 adds four rays tilted that far from vertical (towards +x, +y, -x, -y), any
		// one reaching the sky being enough. Against IW's sky bits from 64 units above the
		// node: vertical 84.9-96.7% (mean 91.1%), tilt 45 87.6-99.0% (mean 92.3%). The rest
		// is mostly static-model roofs (not traced) and nodes IW calls outdoors under a roof
		// 150-400 units up, for which no ceiling height or ray length rule was found.
		bool sky(const vec3& point, double tilt = 0.0, double length = 65536.0) const;

		const world_info& info() const
		{
			return this->info_;
		}

		// the ClipMaterial's name, for reports; "" when out of range
		const char* material_name(int material) const;

	private:
		struct plane
		{
			double normal[3];
			double dist;
			int material;
		};

		struct brush
		{
			double mins[3];
			double maxs[3];
			int contents;
			int model;                  // owner: 0 world, k cmodels[k], -1 none
			bool traced;
			unsigned int first_plane;
			unsigned int plane_count;
			short axial_material[2][3]; // [0] = the mins side, [1] = the maxs side, per axis
		};

		struct triangle
		{
			double v0[3];
			double e1[3];
			double e2[3];
			int contents;
			int material;
			int model;
		};

		// depth-first layout: an inner node's first child follows it, first is the second
		// child's index; a leaf holds count primitives from prims[first]
		struct bvh_node
		{
			double mins[3];
			double maxs[3];
			int contents; // OR of everything below, so a mask skips whole subtrees
			std::uint32_t first;
			std::uint32_t count;
			std::uint32_t axis;
		};

		struct material
		{
			int contents;
			int surface_flags;
		};

		std::vector<material> materials_;
		std::vector<std::string> material_names_;
		std::vector<plane> planes_;
		std::vector<brush> brushes_;
		std::vector<triangle> triangles_;
		std::vector<bvh_node> nodes_;
		std::vector<std::uint32_t> prims_; // < brushes_.size(): brush, else triangle (minus that)
		world_info info_{};

		void build_bvh();

		// any primitive with mask on the segment (any_hit) or the nearest (first hit)
		bool traverse(const vec3& start, const vec3& end, int mask, bool any_hit, trace_result* result) const;
		bool brush_segment(const brush& b, const double* start, const double* delta, double length,
			double* enter, double* leave, int* enter_side) const;
		bool triangle_segment(const triangle& t, const double* start, const double* delta, double* fraction) const;
	};
}
