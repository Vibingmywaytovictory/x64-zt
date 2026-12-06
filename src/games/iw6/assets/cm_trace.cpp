#include <std_include.hpp>
#include "cm_trace.hpp"
#include "clipmap.hpp"

#include <chrono>
#include <numbers>

// 2026-10-08. See cm_trace.hpp. Layout facts this relies on, checked on the 7 stock dumps
// with native path data (chasm, dome_ns, favela_iw6, frag, prisonbreak, strikezone, warhawk)
// and the 29 ports' colmaps:
//   - a brush is the intersection of its brushBounds box (midPoint +- halfSize) and the
//     half-spaces normal . p <= dist of its numsides non-axial sides; axialMaterialNum[0][a] /
//     [1][a] are the materials of the -a / +a box faces;
//   - terrain: every leaf CollisionAabbTree (childCount 0) names one CollisionPartition and the
//     ClipMaterial of its triangles. A partition's triangles are triIndices[3 * (firstTri + k)
//     + 0..2], and those indices are relative to vertex firstVertSegment * 1024: favela_iw6 has
//     97354 verts and segments 0-32 (with the segment, 0 of 136858 triangles index past the
//     verts and the 99th-percentile edge is 570 units; without it 5422 partitions come out as
//     slivers across the map, 99th-percentile edge 4963). The r13 Python prototype ignored the
//     segment; it only mattered on maps with more than 65536 terrain verts.

namespace zonetool::iw6::cm_trace
{
	namespace
	{
		// The ends of a sight ray are excluded by this many units, so a ray that starts or ends
		// on a surface is not blocked by it.
		constexpr double kEndEpsilon = 0.01;
		// A brush blocks only when the segment runs at least this far through it: grazing an
		// edge or sliding along a face does not count.
		constexpr double kOverlapEpsilon = 0.01;
		// Triangle edges are widened by this (in barycentric units) so a ray down a shared edge
		// cannot slip between two triangles.
		constexpr double kBarycentricSlack = 1e-7;
		// Primitive boxes are padded by this for the hierarchy; the exact tests decide.
		constexpr double kBoxPad = 0.05;
		// floor() and clearance() start their vertical ray this far above the point (2026-10-08,
		// S2 review). Terrain triangles have no volume: a ray that starts exactly on one (a node
		// snapped onto terrain, a previous hit position) hits or misses it by float rounding.
		// Measured on the 7 stock maps: a second floor() from the first one's hit lost the floor
		// on 287-799 nodes per map (20-50%) without the lift, on none with it (and none on the
		// 29 ports).
		constexpr double kSurfaceLift = 0.25;

		// hierarchy shape: leaves of up to kLeafSize primitives, binned surface-area splits,
		// no deeper than kMaxDepth (the traversal stack is sized from it)
		constexpr std::uint32_t kLeafSize = 4;
		constexpr std::uint32_t kMaxDepth = 48;
		constexpr std::uint32_t kBins = 16;
		constexpr std::size_t kStackSize = 2 * kMaxDepth + 8;

		// terrain vertex index = triIndices value + firstVertSegment * this (see top of file)
		constexpr std::uint32_t kVertSegment = 1024;

		double dot(const double* a, const double* b)
		{
			return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
		}

		void cross(const double* a, const double* b, double* out)
		{
			out[0] = a[1] * b[2] - a[2] * b[1];
			out[1] = a[2] * b[0] - a[0] * b[2];
			out[2] = a[0] * b[1] - a[1] * b[0];
		}

		// a ray segment start + t * delta, t in [lo, hi]
		struct segment
		{
			double start[3];
			double delta[3];
			double inverse[3];
			bool flat[3];       // delta is 0 on this axis
			double length;
		};

		segment make_segment(const vec3& start, const vec3& end)
		{
			segment s{};
			for (auto a = 0; a < 3; a++)
			{
				s.start[a] = start[a];
				s.delta[a] = end[a] - start[a];
				s.flat[a] = std::abs(s.delta[a]) < 1e-12;
				s.inverse[a] = s.flat[a] ? 0.0 : 1.0 / s.delta[a];
			}
			s.length = std::sqrt(dot(s.delta, s.delta));
			return s;
		}

		bool box_segment(const double* mins, const double* maxs, const segment& s, double lo, double hi)
		{
			for (auto a = 0; a < 3; a++)
			{
				if (s.flat[a])
				{
					if (s.start[a] < mins[a] || s.start[a] > maxs[a])
					{
						return false;
					}
					continue;
				}

				auto near_t = (mins[a] - s.start[a]) * s.inverse[a];
				auto far_t = (maxs[a] - s.start[a]) * s.inverse[a];
				if (near_t > far_t)
				{
					std::swap(near_t, far_t);
				}
				lo = std::max(lo, near_t);
				hi = std::min(hi, far_t);
				if (lo > hi)
				{
					return false;
				}
			}
			return true;
		}

		double surface_area(const double* mins, const double* maxs)
		{
			const auto x = std::max(0.0, maxs[0] - mins[0]);
			const auto y = std::max(0.0, maxs[1] - mins[1]);
			const auto z = std::max(0.0, maxs[2] - mins[2]);
			return 2.0 * (x * y + y * z + z * x);
		}

		struct box
		{
			double mins[3] = {DBL_MAX, DBL_MAX, DBL_MAX};
			double maxs[3] = {-DBL_MAX, -DBL_MAX, -DBL_MAX};

			void add(const double* lo, const double* hi)
			{
				for (auto a = 0; a < 3; a++)
				{
					this->mins[a] = std::min(this->mins[a], lo[a]);
					this->maxs[a] = std::max(this->maxs[a], hi[a]);
				}
			}

			void add(const double* p)
			{
				this->add(p, p);
			}

			double area() const
			{
				return this->mins[0] > this->maxs[0] ? 0.0 : surface_area(this->mins, this->maxs);
			}
		};

		struct prim_ref
		{
			double mins[3];
			double maxs[3];
			double centre[3];
			int contents;
			std::uint32_t prim;
		};

		struct bvh_builder
		{
			std::vector<prim_ref>& refs;
			std::uint32_t max_depth = 0;

			// appends the subtree over refs[begin, end) to out, depth-first
			template <typename Node>
			void build(std::vector<Node>& out, const std::uint32_t begin, const std::uint32_t end, const std::uint32_t depth)
			{
				this->max_depth = std::max(this->max_depth, depth);

				const auto index = static_cast<std::uint32_t>(out.size());
				out.emplace_back();

				box bounds{};
				box centres{};
				auto contents = 0;
				for (auto i = begin; i < end; i++)
				{
					bounds.add(this->refs[i].mins, this->refs[i].maxs);
					centres.add(this->refs[i].centre);
					contents |= this->refs[i].contents;
				}

				const auto make_leaf = [&]()
				{
					auto& node = out[index];
					std::memcpy(node.mins, bounds.mins, sizeof(node.mins));
					std::memcpy(node.maxs, bounds.maxs, sizeof(node.maxs));
					node.contents = contents;
					node.first = begin;
					node.count = end - begin;
					node.axis = 0;
				};

				const auto count = end - begin;
				if (count <= kLeafSize || depth >= kMaxDepth)
				{
					make_leaf();
					return;
				}

				auto axis = 0u;
				for (auto a = 1u; a < 3; a++)
				{
					if (centres.maxs[a] - centres.mins[a] > centres.maxs[axis] - centres.mins[axis])
					{
						axis = a;
					}
				}
				const auto extent = centres.maxs[axis] - centres.mins[axis];
				if (extent < 1e-6)
				{
					// every centre in one spot (stacked copies): no split separates them
					make_leaf();
					return;
				}

				// binned surface-area heuristic
				const auto bin_of = [&](const prim_ref& ref)
				{
					const auto b = static_cast<std::uint32_t>((ref.centre[axis] - centres.mins[axis]) / extent * kBins);
					return std::min(b, kBins - 1);
				};

				box bin_bounds[kBins]{};
				std::uint32_t bin_count[kBins]{};
				for (auto i = begin; i < end; i++)
				{
					const auto b = bin_of(this->refs[i]);
					bin_bounds[b].add(this->refs[i].mins, this->refs[i].maxs);
					bin_count[b]++;
				}

				double right_area[kBins]{};
				std::uint32_t right_count[kBins]{};
				box acc{};
				std::uint32_t n = 0;
				for (auto b = kBins - 1; b > 0; b--)
				{
					acc.add(bin_bounds[b].mins, bin_bounds[b].maxs);
					n += bin_count[b];
					right_area[b] = acc.area();
					right_count[b] = n;
				}

				auto best_cost = DBL_MAX;
				auto best_split = 0u;
				acc = box{};
				n = 0;
				for (auto b = 1u; b < kBins; b++)
				{
					acc.add(bin_bounds[b - 1].mins, bin_bounds[b - 1].maxs);
					n += bin_count[b - 1];
					if (n == 0 || right_count[b] == 0)
					{
						continue;
					}
					const auto cost = n * acc.area() + right_count[b] * right_area[b];
					if (cost < best_cost)
					{
						best_cost = cost;
						best_split = b;
					}
				}

				auto mid = begin;
				if (best_split)
				{
					mid = static_cast<std::uint32_t>(std::partition(this->refs.begin() + begin, this->refs.begin() + end,
						[&](const prim_ref& ref) { return bin_of(ref) < best_split; }) - this->refs.begin());
				}
				if (mid == begin || mid == end)
				{
					mid = begin + count / 2;
					std::nth_element(this->refs.begin() + begin, this->refs.begin() + mid, this->refs.begin() + end,
						[axis](const prim_ref& a, const prim_ref& b) { return a.centre[axis] < b.centre[axis]; });
				}

				this->build(out, begin, mid, depth + 1);
				const auto second = static_cast<std::uint32_t>(out.size());
				this->build(out, mid, end, depth + 1);

				auto& node = out[index];
				std::memcpy(node.mins, bounds.mins, sizeof(node.mins));
				std::memcpy(node.maxs, bounds.maxs, sizeof(node.maxs));
				node.contents = contents;
				node.first = second;
				node.count = 0;
				node.axis = axis;
			}
		};

		double elapsed_ms(const std::chrono::steady_clock::time_point& since)
		{
			return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
		}
	}

	std::unique_ptr<world> world::load(const std::string& colmap_path, std::string* error, const bool submodels)
	{
		auto name = colmap_path;
		if (name.ends_with(".colmap"))
		{
			name.resize(name.size() - std::strlen(".colmap"));
		}

		const auto path = name + ".colmap";
		std::error_code ec;
		const auto size = std::filesystem::file_size(path, ec);
		if (ec)
		{
			*error = "no " + path;
			return nullptr;
		}

		// the parsed arrays are about the file's size; strings and asset stubs add a little
		zone_memory mem(static_cast<std::size_t>(size) * 2 + 64ull * 1024ull * 1024ull);
		clip_map parser;
		clipMap_t* clip = nullptr;
		try
		{
			clip = parser.parse(name, &mem, false);
		}
		catch (const std::exception& ex)
		{
			*error = path + ": " + ex.what();
			return nullptr;
		}

		if (!clip)
		{
			*error = "cannot read " + path;
			return nullptr;
		}

		return std::make_unique<world>(clip, submodels);
	}

	world::world(const clipMap_t* clip, const bool submodels)
	{
		const auto started = std::chrono::steady_clock::now();
		const auto& info = clip->info;

		// Who owns each brush and terrain partition: the world (what the BSP leafs reach) or
		// a brush entity (what cmodels[k].leaf reaches). A leaf brush node with
		// leafBrushCount > 0 lists brushes; otherwise its children sit at childOffset[0] / [1]
		// past it, and a count of -1 adds the node right after it (the brushes straddling the
		// split). With that walk every brush of the stock maps has exactly one owner. Leaf
		// aabb trees work the same way: firstCollAabbIndex / collAabbCount roots, children at
		// u.firstChildIndex, partitions at the childless ones.
		std::vector<int> brush_model(info.numBrushes, -1);
		std::vector<int> partition_model(static_cast<std::size_t>(std::max(clip->partitionCount, 0)), -1);
		{
			std::vector<bool> node_seen(info.leafbrushNodes ? info.leafbrushNodesCount : 0, false);
			std::vector<bool> tree_seen(static_cast<std::size_t>(std::max(clip->aabbTreeCount, 0)), false);
			std::vector<std::int64_t> stack;

			const auto own_brushes = [&](const int root, const int model)
			{
				stack.assign(1, root);
				while (!stack.empty())
				{
					const auto i = stack.back();
					stack.pop_back();
					if (i < 0 || i >= static_cast<std::int64_t>(node_seen.size()) || node_seen[i])
					{
						continue;
					}
					node_seen[i] = true;

					const auto& node = info.leafbrushNodes[i];
					if (node.leafBrushCount > 0)
					{
						for (auto k = 0; node.data.leaf.brushes && k < node.leafBrushCount; k++)
						{
							const auto b = node.data.leaf.brushes[k];
							if (b < brush_model.size() && brush_model[b] < 0)
							{
								brush_model[b] = model;
							}
						}
						continue;
					}
					stack.push_back(i + node.data.children.childOffset[0]);
					stack.push_back(i + node.data.children.childOffset[1]);
					if (node.leafBrushCount < 0)
					{
						stack.push_back(i + 1);
					}
				}
			};

			const auto own_partitions = [&](const cLeaf_t& leaf, const int model)
			{
				stack.clear();
				for (auto k = 0; k < leaf.collAabbCount; k++)
				{
					stack.push_back(static_cast<std::int64_t>(leaf.firstCollAabbIndex) + k);
				}
				while (!stack.empty())
				{
					const auto t = stack.back();
					stack.pop_back();
					if (!clip->aabbTrees || t < 0 || t >= static_cast<std::int64_t>(tree_seen.size()) || tree_seen[t])
					{
						continue;
					}
					tree_seen[t] = true;

					const auto& tree = clip->aabbTrees[t];
					if (tree.childCount == 0)
					{
						const auto p = tree.u.partitionIndex;
						if (p >= 0 && p < static_cast<int>(partition_model.size()) && partition_model[p] < 0)
						{
							partition_model[p] = model;
						}
						continue;
					}
					for (auto k = 0; k < tree.childCount; k++)
					{
						stack.push_back(static_cast<std::int64_t>(tree.u.firstChildIndex) + k);
					}
				}
			};

			for (auto i = 0u; clip->leafs && i < clip->numLeafs; i++)
			{
				own_brushes(clip->leafs[i].leafBrushNode, 0);
				own_partitions(clip->leafs[i], 0);
			}
			for (auto k = 1u; clip->cmodels && k < clip->numSubModels; k++)
			{
				own_brushes(clip->cmodels[k].leaf.leafBrushNode, static_cast<int>(k));
				own_partitions(clip->cmodels[k].leaf, static_cast<int>(k));
			}
			this->info_.submodels = clip->numSubModels > 0 ? clip->numSubModels - 1 : 0;
		}

		const auto traced_model = [submodels](const int model)
		{
			return model == 0 || (submodels && model > 0);
		};

		if (info.materials)
		{
			this->materials_.reserve(info.numMaterials);
			this->material_names_.reserve(info.numMaterials);
			for (auto i = 0u; i < info.numMaterials; i++)
			{
				this->materials_.push_back({info.materials[i].contents, info.materials[i].surfaceFlags});
				this->material_names_.emplace_back(info.materials[i].name ? info.materials[i].name : "");
			}
		}
		this->info_.materials = static_cast<unsigned int>(this->materials_.size());

		if (info.brushes && info.brushBounds && info.brushContents)
		{
			this->brushes_.reserve(info.numBrushes);
			for (auto i = 0u; i < info.numBrushes; i++)
			{
				const auto& src = info.brushes[i];
				const auto& bounds = info.brushBounds[i];

				brush b{};
				for (auto a = 0; a < 3; a++)
				{
					b.mins[a] = static_cast<double>(bounds.midPoint[a]) - bounds.halfSize[a];
					b.maxs[a] = static_cast<double>(bounds.midPoint[a]) + bounds.halfSize[a];
				}
				b.contents = info.brushContents[i];
				b.model = brush_model[i];
				b.traced = traced_model(b.model);
				b.first_plane = static_cast<unsigned int>(this->planes_.size());
				std::memcpy(b.axial_material, src.axialMaterialNum, sizeof(b.axial_material));

				if (b.model < 0)
				{
					this->info_.brushes_unreached++;
				}
				else if (b.model > 0)
				{
					this->info_.brushes_submodel++;
				}

				// 2026-10-08 (S2 review): the parsed brush points at its first side only; the rest
				// are valid because dumpzone writes sides as an offset into info.brushsides (true
				// on all 36 ports and the 7 stock dumps). A side run outside that array would read
				// past the parsed side and follow a stray plane pointer, so such a brush is traced
				// as its box and counted.
				const auto sides_in_array = src.sides && info.brushsides && src.sides >= info.brushsides &&
					src.sides + src.numsides <= info.brushsides + info.numBrushSides;
				if (src.sides && src.numsides && !sides_in_array && b.traced)
				{
					this->info_.brushes_bad_sides++;
				}

				if (sides_in_array && b.traced)
				{
					for (auto k = 0u; k < src.numsides; k++)
					{
						const auto& side = src.sides[k];
						if (!side.plane)
						{
							continue;
						}
						plane p{};
						for (auto a = 0; a < 3; a++)
						{
							p.normal[a] = side.plane->normal[a];
						}
						p.dist = side.plane->dist;
						p.material = side.materialNum;
						this->planes_.push_back(p);
					}
				}
				b.plane_count = static_cast<unsigned int>(this->planes_.size()) - b.first_plane;
				if (b.traced)
				{
					this->info_.brushes++;
					this->info_.brushes_without_sides += b.plane_count == 0;
				}
				// every brush keeps its colmap index; build_bvh() takes the traced ones
				this->brushes_.push_back(b);
			}
		}
		this->info_.brushes_in_colmap = info.numBrushes;
		this->info_.brush_planes = static_cast<unsigned int>(this->planes_.size());

		this->info_.triangles_in_colmap = clip->triCount > 0 ? static_cast<unsigned int>(clip->triCount) : 0;
		if (clip->aabbTrees && clip->partitions && clip->triIndices && clip->verts)
		{
			std::vector<bool> taken(static_cast<std::size_t>(std::max(clip->partitionCount, 0)), false);
			for (auto i = 0; i < clip->aabbTreeCount; i++)
			{
				const auto& tree = clip->aabbTrees[i];
				if (tree.childCount != 0)
				{
					continue;
				}

				const auto p = tree.u.partitionIndex;
				if (p < 0 || p >= clip->partitionCount || taken[p])
				{
					continue;
				}
				taken[p] = true;

				const auto& partition = clip->partitions[p];
				const auto model = partition_model[p];
				if (!traced_model(model))
				{
					if (model > 0)
					{
						this->info_.triangles_submodel += partition.triCount;
					}
					continue;
				}

				const int material = tree.materialIndex;
				const auto contents = material < static_cast<int>(this->materials_.size()) ? this->materials_[material].contents : 0;
				const auto vert_base = static_cast<std::uint32_t>(partition.firstVertSegment) * kVertSegment;

				for (auto k = 0; k < partition.triCount; k++)
				{
					const auto t = partition.firstTri + k;
					if (t < 0 || t >= clip->triCount)
					{
						continue;
					}

					double v[3][3]{};
					auto valid = true;
					for (auto c = 0; c < 3; c++)
					{
						const auto vi = vert_base + clip->triIndices[3 * t + c];
						if (vi >= clip->vertCount)
						{
							valid = false;
							break;
						}
						for (auto a = 0; a < 3; a++)
						{
							v[c][a] = clip->verts[vi][a];
						}
					}

					triangle tri{};
					if (valid)
					{
						for (auto a = 0; a < 3; a++)
						{
							tri.v0[a] = v[0][a];
							tri.e1[a] = v[1][a] - v[0][a];
							tri.e2[a] = v[2][a] - v[0][a];
						}
						double n[3];
						cross(tri.e1, tri.e2, n);
						valid = dot(n, n) > 1e-12;
					}
					if (!valid)
					{
						continue;
					}

					tri.contents = contents;
					tri.material = material;
					tri.model = model;
					this->triangles_.push_back(tri);
				}
			}
		}
		this->info_.triangles = static_cast<unsigned int>(this->triangles_.size());
		this->info_.triangles_skipped = this->info_.triangles_in_colmap - std::min(this->info_.triangles_in_colmap,
			this->info_.triangles + this->info_.triangles_submodel);
		this->info_.static_models = clip->numStaticModels;

		this->build_bvh();
		this->info_.build_ms = elapsed_ms(started);
	}

	void world::build_bvh()
	{
		std::vector<prim_ref> refs;
		refs.reserve(this->brushes_.size() + this->triangles_.size());

		for (auto i = 0u; i < this->brushes_.size(); i++)
		{
			const auto& b = this->brushes_[i];
			if (!b.traced)
			{
				continue;
			}
			prim_ref ref{};
			for (auto a = 0; a < 3; a++)
			{
				ref.mins[a] = b.mins[a] - kBoxPad;
				ref.maxs[a] = b.maxs[a] + kBoxPad;
				ref.centre[a] = (b.mins[a] + b.maxs[a]) * 0.5;
			}
			ref.contents = b.contents;
			ref.prim = i;
			refs.push_back(ref);
		}

		const auto brush_count = static_cast<std::uint32_t>(this->brushes_.size());
		for (auto i = 0u; i < this->triangles_.size(); i++)
		{
			const auto& t = this->triangles_[i];
			prim_ref ref{};
			for (auto a = 0; a < 3; a++)
			{
				const auto v1 = t.v0[a] + t.e1[a];
				const auto v2 = t.v0[a] + t.e2[a];
				ref.mins[a] = std::min({t.v0[a], v1, v2}) - kBoxPad;
				ref.maxs[a] = std::max({t.v0[a], v1, v2}) + kBoxPad;
				ref.centre[a] = (ref.mins[a] + ref.maxs[a]) * 0.5;
			}
			ref.contents = t.contents;
			ref.prim = brush_count + i;
			refs.push_back(ref);
		}

		this->nodes_.clear();
		this->prims_.clear();
		if (refs.empty())
		{
			return;
		}

		this->nodes_.reserve(refs.size() * 2 / kLeafSize + 16);
		bvh_builder builder{refs};
		builder.build(this->nodes_, 0, static_cast<std::uint32_t>(refs.size()), 0);

		this->prims_.reserve(refs.size());
		for (const auto& ref : refs)
		{
			this->prims_.push_back(ref.prim);
		}

		this->info_.bvh_nodes = static_cast<unsigned int>(this->nodes_.size());
		this->info_.bvh_depth = builder.max_depth;
	}

	bool world::brush_segment(const brush& b, const double* start, const double* delta, const double length,
		double* enter, double* leave, int* enter_side) const
	{
		auto t0 = *enter;
		auto t1 = *leave;
		// the last entering crossing along the whole line, also when it lies before the segment's
		// start, and its side: 0-5 the box face 2 * axis + (0 = mins, 1 = maxs), 6 + k plane k
		auto last_entry = -DBL_MAX;
		auto side = -1;

		for (auto a = 0; a < 3; a++)
		{
			if (std::abs(delta[a]) < 1e-12)
			{
				if (start[a] < b.mins[a] || start[a] > b.maxs[a])
				{
					return false;
				}
				continue;
			}

			const auto inverse = 1.0 / delta[a];
			const auto at_mins = (b.mins[a] - start[a]) * inverse;
			const auto at_maxs = (b.maxs[a] - start[a]) * inverse;
			const auto entering = delta[a] > 0.0 ? at_mins : at_maxs;
			const auto leaving = delta[a] > 0.0 ? at_maxs : at_mins;
			if (entering > last_entry)
			{
				last_entry = entering;
				side = 2 * a + (delta[a] > 0.0 ? 0 : 1);
			}
			t0 = std::max(t0, entering);
			t1 = std::min(t1, leaving);
			if (t0 > t1)
			{
				return false;
			}
		}

		for (auto k = 0u; k < b.plane_count; k++)
		{
			const auto& p = this->planes_[b.first_plane + k];
			const auto den = dot(p.normal, delta);
			const auto num = p.dist - dot(p.normal, start);
			if (std::abs(den) < 1e-12)
			{
				if (num < 0.0)
				{
					return false; // parallel and outside
				}
				continue;
			}

			const auto t = num / den;
			if (den < 0.0)
			{
				if (t > last_entry)
				{
					last_entry = t;
					side = 6 + static_cast<int>(k);
				}
				t0 = std::max(t0, t);
			}
			else
			{
				t1 = std::min(t1, t);
			}
			if (t0 > t1)
			{
				return false;
			}
		}

		if ((t1 - t0) * length <= kOverlapEpsilon)
		{
			return false;
		}

		// 2026-10-08 (S2 review): a start on a face, or within kOverlapEpsilon inside it, enters
		// through that face at the start. Only a start deeper inside is start-solid (side -1).
		// Before, a first_hit() from a point snapped onto a brush face (a previous hit position,
		// float rounding either side of the face) came back start-solid by chance.
		if ((*enter - last_entry) * length > kOverlapEpsilon)
		{
			side = -1;
		}

		*enter = t0;
		*leave = t1;
		*enter_side = side;
		return true;
	}

	bool world::triangle_segment(const triangle& t, const double* start, const double* delta, double* fraction) const
	{
		double h[3];
		cross(delta, t.e2, h);
		const auto a = dot(t.e1, h);
		if (std::abs(a) < 1e-12)
		{
			return false; // parallel to the triangle
		}

		const auto inverse = 1.0 / a;
		const double s[3] = {start[0] - t.v0[0], start[1] - t.v0[1], start[2] - t.v0[2]};
		const auto u = inverse * dot(s, h);
		if (u < -kBarycentricSlack || u > 1.0 + kBarycentricSlack)
		{
			return false;
		}

		double q[3];
		cross(s, t.e1, q);
		const auto v = inverse * dot(delta, q);
		if (v < -kBarycentricSlack || u + v > 1.0 + kBarycentricSlack)
		{
			return false;
		}

		*fraction = inverse * dot(t.e2, q);
		return true;
	}

	bool world::traverse(const vec3& start, const vec3& end, const int mask, const bool any_hit, trace_result* result) const
	{
		if (this->nodes_.empty())
		{
			return false;
		}

		const auto seg = make_segment(start, end);
		if (seg.length <= 0.0)
		{
			return false;
		}

		// sight rays leave their end points out; first-hit queries keep the start
		const auto lo = any_hit ? kEndEpsilon / seg.length : 0.0;
		auto hi = any_hit ? 1.0 - kEndEpsilon / seg.length : 1.0;
		if (lo >= hi)
		{
			return false;
		}

		const auto brush_count = static_cast<std::uint32_t>(this->brushes_.size());
		auto found = false;

		std::uint32_t stack[kStackSize];
		std::size_t top = 0;
		stack[top++] = 0;

		while (top)
		{
			const auto& node = this->nodes_[stack[--top]];
			if (!(node.contents & mask) || !box_segment(node.mins, node.maxs, seg, lo, hi))
			{
				continue;
			}

			if (node.count == 0)
			{
				// nearer child last, so it is visited first
				const auto first_child = static_cast<std::uint32_t>(&node - this->nodes_.data()) + 1;
				if (seg.delta[node.axis] >= 0.0)
				{
					stack[top++] = node.first;
					stack[top++] = first_child;
				}
				else
				{
					stack[top++] = first_child;
					stack[top++] = node.first;
				}
				continue;
			}

			for (auto i = node.first; i < node.first + node.count; i++)
			{
				const auto prim = this->prims_[i];
				if (prim < brush_count)
				{
					const auto& b = this->brushes_[prim];
					if (!(b.contents & mask))
					{
						continue;
					}

					auto enter = lo;
					auto leave = hi;
					auto side = -1;
					if (!this->brush_segment(b, seg.start, seg.delta, seg.length, &enter, &leave, &side))
					{
						continue;
					}
					if (any_hit)
					{
						return true;
					}
					if (enter < hi || !found)
					{
						found = true;
						hi = enter;

						*result = {};
						result->hit = true;
						result->fraction = enter;
						result->contents = b.contents;
						result->kind = primitive::brush;
						result->index = prim;
						result->model = b.model;
						if (side < 0)
						{
							result->start_solid = true;
						}
						else if (side < 6)
						{
							const auto axis = side / 2;
							const auto at_maxs = side % 2;
							result->normal[axis] = at_maxs ? 1.0 : -1.0;
							result->material = b.axial_material[at_maxs][axis];
						}
						else
						{
							const auto& p = this->planes_[b.first_plane + side - 6];
							result->normal = {p.normal[0], p.normal[1], p.normal[2]};
							result->material = p.material;
						}
					}
				}
				else
				{
					const auto& t = this->triangles_[prim - brush_count];
					if (!(t.contents & mask))
					{
						continue;
					}

					double fraction;
					if (!this->triangle_segment(t, seg.start, seg.delta, &fraction) || fraction <= lo || fraction >= hi)
					{
						continue;
					}
					if (any_hit)
					{
						return true;
					}

					found = true;
					hi = fraction;

					*result = {};
					result->hit = true;
					result->fraction = fraction;
					result->contents = t.contents;
					result->material = t.material;
					result->kind = primitive::triangle;
					result->index = prim - brush_count;
					result->model = t.model;

					double n[3];
					cross(t.e1, t.e2, n);
					const auto len = std::sqrt(dot(n, n));
					const auto facing = dot(n, seg.delta) > 0.0 ? -1.0 : 1.0;
					result->normal = {facing * n[0] / len, facing * n[1] / len, facing * n[2] / len};
				}
			}
		}

		if (found && result)
		{
			if (result->material >= 0 && result->material < static_cast<int>(this->materials_.size()))
			{
				result->surface_flags = this->materials_[result->material].surface_flags;
			}
			else
			{
				result->material = -1;
			}
			for (auto a = 0; a < 3; a++)
			{
				result->position[a] = seg.start[a] + result->fraction * seg.delta[a];
			}
		}
		return found;
	}

	bool world::sight(const vec3& start, const vec3& end, const int mask) const
	{
		return !this->traverse(start, end, mask, true, nullptr);
	}

	trace_result world::first_hit(const vec3& start, const vec3& end, const int mask) const
	{
		trace_result result{};
		if (!this->traverse(start, end, mask, false, &result))
		{
			result = {};
			result.position = end;
		}
		return result;
	}

	std::optional<double> world::floor(const vec3& point, const double max_drop, const int mask) const
	{
		// from kSurfaceLift up, so a point on a floor gets that floor (see kSurfaceLift)
		const auto hit = this->first_hit({point[0], point[1], point[2] + kSurfaceLift}, {point[0], point[1], point[2] - max_drop}, mask);
		if (!hit.hit || hit.start_solid)
		{
			return {};
		}
		return hit.position[2];
	}

	double world::clearance(const vec3& point, const double max_up, const int mask) const
	{
		// from kSurfaceLift up, so the floor a point stands on is not its ceiling
		const auto lift = std::min(kSurfaceLift, max_up * 0.5);
		const auto hit = this->first_hit({point[0], point[1], point[2] + lift}, {point[0], point[1], point[2] + max_up}, mask);
		if (!hit.hit)
		{
			return max_up;
		}
		return hit.start_solid ? 0.0 : std::clamp(hit.position[2] - point[2], 0.0, max_up);
	}

	bool world::sky(const vec3& point, const double tilt, const double length) const
	{
		const auto reaches_sky = [&](const double x, const double y, const double z)
		{
			const auto hit = this->first_hit(point, {point[0] + x * length, point[1] + y * length, point[2] + z * length}, mask_sky);
			return !hit.hit || (hit.contents & contents_sky) != 0;
		};

		if (reaches_sky(0.0, 0.0, 1.0))
		{
			return true;
		}
		if (tilt <= 0.0)
		{
			return false;
		}

		const auto radians = tilt * std::numbers::pi / 180.0;
		const auto across = std::sin(radians);
		const auto up = std::cos(radians);
		return reaches_sky(across, 0.0, up) || reaches_sky(0.0, across, up) ||
			reaches_sky(-across, 0.0, up) || reaches_sky(0.0, -across, up);
	}

	const char* world::material_name(const int material) const
	{
		if (material < 0 || material >= static_cast<int>(this->material_names_.size()))
		{
			return "";
		}
		return this->material_names_[material].data();
	}
}
