#include <std_include.hpp>
#include "path_strategy.hpp"

#include <atomic>
#include <chrono>
#include <thread>

// 2026-10-08. What the engine reads, measured on the 7 stock _path dumps and the decrypted
// .text of iw6mp64_ship.exe (iw6-mod minidump of 2026-10-04):
//   - zone nodes: the last zoneCount nodes, type 0, origin = the centre of their members'
//     bounding box (exact on all 7 maps), no strings, wOverlapNode -1/-1, not in the kd-tree.
//     They link only to each other, one directed link per zone pair a regular link joins,
//     fDist the 3D centre distance (regular links store the 2D distance). nodes[R + z] is
//     zone z's node (0x14037A5B0), and pathZones[R + z] == z.
//   - pathZones: one byte per node, 255 = no zone (stock: the 0-4 isolated nodes).
//   - pathVis: the packed triangle, bit i*(i-1)/2 + j for i > j. Zone nodes have rows too;
//     "visible from at least half the members" reproduces IW's rows on 93.6-98.0% of zone-to-
//     node pairs and 84.6-97.2% of zone-to-zone pairs (the best of the thresholds tried, with
//     IW's own zones). This pass's zones are larger, so fewer linked zone pairs pass: 0-17% of
//     zone links read visible on the ports against 26-49% on IW's maps (the fallback since S4:
//     with collision the zone rows are traced, below).
//   - pathExposure: 33 bytes per node, then one sky bit per node (exposureBytes = 33N +
//     ceil(N/8)). Bytes 0-7 / 8-15 / 16-23 = stand / crouch / prone, one per 45-degree yaw
//     sector, ceil(farthest 3D distance to a visible node in that sector / 100) - exact on
//     100% of favela_iw6's entries from its pathVis (maps with corner nodes use no-peek rows:
//     without collision this pass writes none, and with pathNoPeekVis NULL the engine reads
//     pathVis, 0x14037D7F0, so pathVis is the consistent source; with collision see S4
//     below). Bytes 24-31 track the sum of the
//     traffic bytes of the nodes visible in the sector (correlation 0.95-0.97). Byte 32 is the
//     node's traffic, 0 on zone nodes; exactly one node per map holds 255.
//   - IW's generator is not in the exe; zones here are grown from the graph, so they will not
//     match IW's partition node for node. On mp_dome_ns, mp_prisonbreak, mp_favela_iw6 and
//     mp_strikezone (regular nodes only, IW's zones stripped) this pass gets NMI 0.76-0.84 to
//     IW's zones, 13 / 25 / 36 / 28 zones against IW's 13 / 51 / 98 / 49 (8 / 21 / 51 / 28
//     without the 0x100 transition zones, which this pass does not make: their flag changes
//     hunting and three node scorers, 0x14037EFB0), stand exposure equal to IW's on 91-98% of
//     entries, traffic Pearson 0.81-0.95, block 3 Pearson 0.87-0.95 (scratchpad
//     r14\S1\strategy_proto.py, the reference this file matches byte for byte).
//
// 2026-10-08 (S4), the traced parts, with the map's collision (cm_trace.hpp, world brushes and
// terrain, no static models). What IW's data shows and how close this gets (-pathselftest on
// the 7 stock maps, path_selftest.cpp, which runs these same functions on IW's own nodes):
//   - zone rows: traced from the zone node's own point (eye to eye) they match IW's on
//     98.96-99.96% where the majority rule above got 93.6-98.0% / 84.6-97.2%; so with
//     collision they are traced, and the majority rule is only the fallback.
//   - pathNoPeekVis: rows for exactly the COVER_LEFT / COVER_RIGHT nodes, in node order, each
//     with its own bit set and bits for the zone nodes too, traced from the node itself (no
//     peek-out); with no corner node IW still ships the row index, all -1 (favela_iw6). The
//     traced block has IW's row index byte for byte on all 7 maps and IW's bits on 99.49-100%.
//   - stand exposure uses the engine's no-peek rule (0x14037D7F0: row of the viewer, else row of
//     the target, else pathVis) with the zone nodes as targets: recomputed that way from IW's
//     own pathVis and rows it is exact on 99.95-100% of entries, with the traced rows on
//     99.25-100%. Crouch and prone keep the targets that a ray from the viewer's crouch / prone
//     height to the target's eye reaches (heights and numbers: trace_settings).
//   - sky bit: the upward ray from the sky height reaches the sky (nothing with 0x801, or sky
//     contents first). Zone nodes get one too; the engine's indoor share counts only regular
//     nodes (0x14037EEC0). With IW's zones, the traced bits find 86-100% of IW's outdoor zones
//     (indoor share under 0.25, level.outside_zones) and add 0-5 IW has as indoor, per map.

namespace zonetool::iw6::path_strategy
{
	namespace
	{
		// Zone growing. A zone starts at the free node that sees the most nodes around it and
		// takes linked nodes within kZoneRadius (2D) and kZoneHeight of the seed that see the
		// seed and at least kZoneSeeShare of the members so far. Zones under kZoneMinSize nodes
		// fold into the linked zone they share most links with; then linked zones merge while
		// the union stays kZoneMergeVis mutually visible and within kZoneMergeExtent. Traversal
		// nodes join the zone most of their neighbours are in, and pockets only traversal links
		// reach fold like the small zones (IW makes those 0x100 transition zones). Tuned on
		// the stock maps above (grid over radius 600-1200, height 128-192, share 0.5-0.75,
		// minimum 8-16, merge 0.55-0.75 / 1200-1800).
		constexpr double kZoneRadius = 800.0;
		constexpr double kZoneHeight = 160.0;
		constexpr double kZoneSeeShare = 0.75;
		constexpr unsigned int kZoneMinSize = 12;
		constexpr double kZoneMergeVis = 0.6;
		constexpr double kZoneMergeExtent = 1600.0;

		// pathZones is a byte and 255 means "no zone"; the hunt zone mask is 256 bits.
		constexpr unsigned int kMaxZones = 254;
		// SP_PathNode and the zone spawner stop at 0x2000 nodes.
		constexpr unsigned int kMaxNodes = 0x2000;

		// Block 3 = this times the sum of the traffic of the nodes visible in the sector; least
		// squares of IW's block 3 against this pass's own traffic gives 0.093-0.134 on the four
		// maps (0.11-0.14 against IW's traffic, whose zero share is higher).
		constexpr double kTrafficExposureScale = 0.1;

		constexpr unsigned char kNoZone = 255;
		constexpr unsigned int kExposureRecord = 33;

		bool is_negotiation(const std::uint16_t type)
		{
			return type == NODE_NEGOTIATION_BEGIN || type == NODE_NEGOTIATION_END ||
				type == NODE_NEGOTIATION_BEGIN_3D || type == NODE_NEGOTIATION_END_3D;
		}

		std::uint64_t triangle_bits(const std::uint64_t n)
		{
			return n < 2 ? 0 : n * (n - 1) / 2;
		}

		std::uint64_t triangle_bytes(const std::uint64_t n)
		{
			return (triangle_bits(n) + 7) / 8;
		}

		// the traced parts run on every core: each item writes only its own outputs, so the
		// result does not depend on the thread count
		template <typename Body>
		void parallel_for(const std::size_t count, Body&& body)
		{
			const auto workers = std::min<std::size_t>(std::clamp(std::thread::hardware_concurrency(), 1u, 32u), std::max<std::size_t>(count, 1));
			std::atomic<std::size_t> next{0};
			std::vector<std::thread> pool;
			for (std::size_t w = 0; w < workers; w++)
			{
				pool.emplace_back([&]()
				{
					for (;;)
					{
						const auto item = next.fetch_add(1);
						if (item >= count)
						{
							break;
						}
						body(item);
					}
				});
			}
			for (auto& thread : pool)
			{
				thread.join();
			}
		}

		cm_trace::vec3 above(const pathnode_t& node, const double height)
		{
			const auto& o = node.constant.vLocalOrigin;
			return {static_cast<double>(o[0]), static_cast<double>(o[1]), static_cast<double>(o[2]) + height};
		}

		// symmetric visibility of the regular nodes, one byte per pair, the diagonal set
		// (Path_NodesVisible: a node sees itself)
		struct vis_matrix
		{
			std::size_t n{};
			std::vector<std::uint8_t> v{};

			bool operator()(const std::size_t i, const std::size_t j) const
			{
				return v[i * n + j] != 0;
			}
		};

		vis_matrix read_vis(const unsigned char* tri, const std::size_t n)
		{
			vis_matrix m{n, std::vector<std::uint8_t>(n * n, 0)};
			for (std::size_t i = 0; i < n; i++)
			{
				m.v[i * n + i] = 1;
				const auto row = triangle_bits(i);
				for (std::size_t j = 0; j < i; j++)
				{
					const auto bit = row + j;
					if ((tri[bit >> 3] >> (bit & 7)) & 1)
					{
						m.v[i * n + j] = 1;
						m.v[j * n + i] = 1;
					}
				}
			}
			return m;
		}

		struct graph
		{
			std::size_t r{};
			std::vector<std::array<float, 3>> origin{};
			std::vector<bool> negotiation{};
			std::vector<std::vector<std::uint32_t>> adj{};   // undirected, sorted, no self
			std::vector<std::vector<std::pair<std::uint32_t, double>>> out{};   // links as stored
		};

		graph read_graph(const PathData* asset)
		{
			graph g{};
			g.r = asset->nodeCount;
			g.origin.resize(g.r);
			g.negotiation.resize(g.r);
			g.adj.resize(g.r);
			g.out.resize(g.r);

			std::vector<std::set<std::uint32_t>> adj(g.r);
			for (std::size_t i = 0; i < g.r; i++)
			{
				const auto& c = asset->nodes[i].constant;
				std::memcpy(g.origin[i].data(), c.vLocalOrigin, sizeof(float[3]));
				g.negotiation[i] = is_negotiation(c.type);
				for (auto k = 0u; c.Links && k < c.totalLinkCount; k++)
				{
					const std::uint32_t j = c.Links[k].nodeNum;
					if (j >= g.r)
					{
						continue;
					}
					g.out[i].emplace_back(j, static_cast<double>(c.Links[k].fDist));
					if (j != i)
					{
						adj[i].insert(j);
						adj[j].insert(static_cast<std::uint32_t>(i));
					}
				}
			}
			for (std::size_t i = 0; i < g.r; i++)
			{
				g.adj[i].assign(adj[i].begin(), adj[i].end());
			}
			return g;
		}

		template <typename T>
		T best_of(const std::map<T, unsigned int>& counts)
		{
			// most links; ties to the lower zone id (std::map iterates in id order)
			auto best = counts.begin();
			for (auto it = counts.begin(); it != counts.end(); ++it)
			{
				if (it->second > best->second)
				{
					best = it;
				}
			}
			return best->first;
		}

		// A zone under min_size nodes joins the linked zone it shares most links with (ties to the
		// lower id); smallest first, one at a time, until none can.
		void merge_small_zones(const graph& g, std::vector<int>& zone, const unsigned int min_size)
		{
			const auto r = g.r;
			for (;;)
			{
				std::map<int, unsigned int> sizes;
				for (const auto z : zone)
				{
					if (z >= 0)
					{
						sizes[z]++;
					}
				}

				std::vector<std::pair<unsigned int, int>> order;
				for (const auto& [z, s] : sizes)
				{
					order.emplace_back(s, z);
				}
				std::sort(order.begin(), order.end());

				auto merged = false;
				for (const auto& [s, z] : order)
				{
					if (s >= min_size)
					{
						break;
					}

					std::map<int, unsigned int> counts;
					for (std::size_t i = 0; i < r; i++)
					{
						if (zone[i] != z)
						{
							continue;
						}
						for (const auto j : g.adj[i])
						{
							if (zone[j] >= 0 && zone[j] != z)
							{
								counts[zone[j]]++;
							}
						}
					}
					if (counts.empty())
					{
						continue;
					}

					const auto target = best_of(counts);
					for (auto& x : zone)
					{
						if (x == z)
						{
							x = target;
						}
					}
					merged = true;
					break;
				}

				if (!merged)
				{
					break;
				}
			}
		}

		// one zone id per regular node, kNoZone for isolated nodes; ids 0..Z-1 numbered in the
		// order of each zone's first node
		std::vector<std::uint8_t> grow_zones(const graph& g, const vis_matrix& vis, const unsigned int min_size,
			unsigned int* zone_count)
		{
			const auto r = g.r;
			std::vector<int> zone(r, -1);

			auto d2 = [&](const std::size_t a, const std::size_t b)
			{
				return std::hypot(static_cast<double>(g.origin[a][0]) - static_cast<double>(g.origin[b][0]),
					static_cast<double>(g.origin[a][1]) - static_cast<double>(g.origin[b][1]));
			};
			auto height = [&](const std::size_t a, const std::size_t b)
			{
				return std::abs(static_cast<double>(g.origin[a][2]) - static_cast<double>(g.origin[b][2]));
			};

			// seed priority: how many non-traversal nodes a node sees within the zone radius
			std::vector<unsigned int> score(r, 0);
			for (std::size_t i = 0; i < r; i++)
			{
				for (std::size_t j = 0; j < r; j++)
				{
					if (!g.negotiation[j] && vis(i, j) && d2(i, j) <= kZoneRadius && height(i, j) <= kZoneHeight)
					{
						score[i]++;
					}
				}
			}

			std::vector<std::uint32_t> seeds;
			for (std::uint32_t i = 0; i < r; i++)
			{
				if (!g.negotiation[i] && !g.adj[i].empty())
				{
					seeds.push_back(i);
				}
			}
			std::stable_sort(seeds.begin(), seeds.end(), [&](const std::uint32_t a, const std::uint32_t b)
			{
				return score[a] > score[b];
			});

			// 1. grow
			int next = 0;
			std::vector<int> seen(r);
			std::vector<std::uint8_t> queued(r);
			for (const auto seed : seeds)
			{
				if (zone[seed] >= 0)
				{
					continue;
				}

				const auto id = next++;
				zone[seed] = id;
				std::size_t members = 1;
				for (std::size_t k = 0; k < r; k++)
				{
					seen[k] = vis(k, seed) ? 1 : 0;
				}

				std::fill(queued.begin(), queued.end(), std::uint8_t(0));
				std::deque<std::uint32_t> queue;
				queued[seed] = 1;
				for (const auto k : g.adj[seed])
				{
					queued[k] = 1;
					queue.push_back(k);
				}

				while (!queue.empty())
				{
					const auto n = queue.front();
					queue.pop_front();

					if (zone[n] >= 0 || g.negotiation[n])
					{
						continue;
					}
					if (d2(n, seed) > kZoneRadius || height(n, seed) > kZoneHeight || !vis(n, seed))
					{
						continue;
					}
					if (static_cast<double>(seen[n]) < kZoneSeeShare * static_cast<double>(members))
					{
						continue;
					}

					zone[n] = id;
					members++;
					for (std::size_t k = 0; k < r; k++)
					{
						seen[k] += vis(k, n) ? 1 : 0;
					}
					for (const auto k : g.adj[n])
					{
						if (!queued[k])
						{
							queued[k] = 1;
							queue.push_back(k);
						}
					}
				}
			}

			// 2. small zones fold into a linked neighbour
			merge_small_zones(g, zone, min_size);

			// 3. merge linked zones while the union stays mutually visible and compact: the pair
			// with the highest union visibility first (ties to the lowest pair)
			{
				std::map<int, std::vector<std::uint32_t>> members;
				for (std::uint32_t i = 0; i < r; i++)
				{
					if (zone[i] >= 0)
					{
						members[zone[i]].push_back(i);
					}
				}

				// visible pairs between and within zones (the diagonal counts, as a node sees itself)
				std::map<int, std::size_t> index;
				std::vector<int> ids;
				for (const auto& [z, m] : members)
				{
					index[z] = ids.size();
					ids.push_back(z);
				}
				const auto zc = ids.size();
				std::vector<std::uint64_t> pairs(zc * zc, 0);
				std::vector<std::array<double, 4>> box(zc);   // min x, max x, min y, max y
				std::vector<std::uint64_t> size(zc, 0);
				for (std::size_t a = 0; a < zc; a++)
				{
					const auto& ma = members[ids[a]];
					size[a] = ma.size();
					box[a] = {1e30, -1e30, 1e30, -1e30};
					for (const auto i : ma)
					{
						box[a][0] = std::min(box[a][0], static_cast<double>(g.origin[i][0]));
						box[a][1] = std::max(box[a][1], static_cast<double>(g.origin[i][0]));
						box[a][2] = std::min(box[a][2], static_cast<double>(g.origin[i][1]));
						box[a][3] = std::max(box[a][3], static_cast<double>(g.origin[i][1]));
					}
					for (std::size_t b = 0; b <= a; b++)
					{
						std::uint64_t count = 0;
						for (const auto i : ma)
						{
							for (const auto j : members[ids[b]])
							{
								count += vis(i, j) ? 1 : 0;
							}
						}
						pairs[a * zc + b] = count;
						pairs[b * zc + a] = count;
					}
				}

				for (;;)
				{
					std::set<std::pair<std::size_t, std::size_t>> linked;
					for (std::size_t i = 0; i < r; i++)
					{
						if (zone[i] < 0)
						{
							continue;
						}
						for (const auto j : g.adj[i])
						{
							if (zone[j] >= 0 && zone[j] != zone[i])
							{
								const auto a = index[zone[i]];
								const auto b = index[zone[j]];
								linked.emplace(std::min(a, b), std::max(a, b));
							}
						}
					}

					auto found = false;
					auto best_vis = 0.0;
					std::size_t best_a = 0, best_b = 0;
					for (const auto& [a, b] : linked)
					{
						const auto extent = std::max(std::max(box[a][1], box[b][1]) - std::min(box[a][0], box[b][0]),
							std::max(box[a][3], box[b][3]) - std::min(box[a][2], box[b][2]));
						if (extent > kZoneMergeExtent)
						{
							continue;
						}

						const auto n = size[a] + size[b];
						const auto visible = pairs[a * zc + a] + pairs[b * zc + b] + 2 * pairs[a * zc + b];
						const auto share = static_cast<double>(visible) / static_cast<double>(n * n);
						if (share >= kZoneMergeVis && (!found || share > best_vis))
						{
							found = true;
							best_vis = share;
							best_a = a;
							best_b = b;
						}
					}

					if (!found)
					{
						break;
					}

					// b joins a
					const auto za = ids[best_a];
					const auto zb = ids[best_b];
					for (auto& x : zone)
					{
						if (x == zb)
						{
							x = za;
						}
					}
					const auto self = pairs[best_a * zc + best_a] + pairs[best_b * zc + best_b] + 2 * pairs[best_a * zc + best_b];
					for (std::size_t k = 0; k < zc; k++)
					{
						if (k == best_a || k == best_b)
						{
							continue;
						}
						pairs[best_a * zc + k] += pairs[best_b * zc + k];
						pairs[k * zc + best_a] = pairs[best_a * zc + k];
					}
					pairs[best_a * zc + best_a] = self;
					size[best_a] += size[best_b];
					box[best_a][0] = std::min(box[best_a][0], box[best_b][0]);
					box[best_a][1] = std::max(box[best_a][1], box[best_b][1]);
					box[best_a][2] = std::min(box[best_a][2], box[best_b][2]);
					box[best_a][3] = std::max(box[best_a][3], box[best_b][3]);
					size[best_b] = 0;
				}
			}

			// 4. traversal nodes, and whatever growing could not reach, take the majority zone of
			// their zoned non-traversal neighbours (else of any zoned neighbour), in rounds
			for (;;)
			{
				std::vector<std::pair<std::size_t, int>> updates;
				for (std::size_t i = 0; i < r; i++)
				{
					if (zone[i] >= 0 || g.adj[i].empty())
					{
						continue;
					}

					std::map<int, unsigned int> counts;
					for (const auto j : g.adj[i])
					{
						if (zone[j] >= 0 && !g.negotiation[j])
						{
							counts[zone[j]]++;
						}
					}
					if (counts.empty())
					{
						for (const auto j : g.adj[i])
						{
							if (zone[j] >= 0)
							{
								counts[zone[j]]++;
							}
						}
					}
					if (!counts.empty())
					{
						updates.emplace_back(i, best_of(counts));
					}
				}

				if (updates.empty())
				{
					break;
				}
				for (const auto& [i, z] : updates)
				{
					zone[i] = z;
				}
			}

			// 5. pockets only traversal links reach: their nodes had no zoned neighbour in step 2
			merge_small_zones(g, zone, min_size);

			// 6. number the zones in the order of their first node
			std::map<int, unsigned int> label;
			for (std::size_t i = 0; i < r; i++)
			{
				if (zone[i] >= 0 && !label.contains(zone[i]))
				{
					const auto next_label = static_cast<unsigned int>(label.size());
					label[zone[i]] = next_label;
				}
			}

			std::vector<std::uint8_t> result(r, kNoZone);
			for (std::size_t i = 0; i < r; i++)
			{
				if (zone[i] >= 0)
				{
					const auto l = label[zone[i]];
					result[i] = static_cast<std::uint8_t>(l < kNoZone ? l : kNoZone);
				}
			}
			*zone_count = static_cast<unsigned int>(label.size());
			return result;
		}

		// The engine's sector of a world yaw (GetNodeExposure 0x14037CD00):
		// (180 - trunc(-AngleNormalize180(yaw))) / 45, i.e. sector d covers [-180 + 45d, -135 + 45d).
		unsigned int sector_of(const double delta_x, const double delta_y)
		{
			const auto yaw = std::atan2(delta_y, delta_x) * (180.0 / std::numbers::pi);
			auto t = std::fmod(yaw + 180.0, 360.0);
			if (t < 0.0)
			{
				t += 360.0;
			}
			const auto normalized = t - 180.0;
			const auto truncated = static_cast<int>(-normalized);
			return static_cast<unsigned int>((180 - truncated) / 45) % 8u;
		}

		// Traffic: betweenness over the directed link graph (fDist weights) of the shortest paths
		// between the nodes the map's spawn points snap to, scaled so the busiest node is 255.
		// IW's generator is unknown; this matches its traffic byte with Pearson 0.81-0.95 where
		// all-pairs betweenness only reaches 0.58-0.83 (r13 design\traffic_cal.py).
		std::vector<std::uint8_t> compute_traffic(const graph& g, const std::vector<std::array<double, 3>>& spawns,
			unsigned int* spawn_nodes)
		{
			const auto r = g.r;
			std::vector<std::uint8_t> traffic(r, 0);
			*spawn_nodes = 0;

			std::set<std::uint32_t> sources;
			for (const auto& s : spawns)
			{
				auto best = -1.0;
				std::int64_t best_node = -1;
				for (std::uint32_t i = 0; i < r; i++)
				{
					if (g.adj[i].empty())
					{
						continue;
					}
					const auto delta_x = static_cast<double>(g.origin[i][0]) - static_cast<double>(s[0]);
					const auto delta_y = static_cast<double>(g.origin[i][1]) - static_cast<double>(s[1]);
					const auto delta_z = static_cast<double>(g.origin[i][2]) - static_cast<double>(s[2]);
					const auto d = delta_x * delta_x + delta_y * delta_y + 4.0 * (delta_z * delta_z);   // prefer the same floor
					if (best_node < 0 || d < best)
					{
						best = d;
						best_node = i;
					}
				}
				if (best_node >= 0)
				{
					sources.insert(static_cast<std::uint32_t>(best_node));
				}
			}

			*spawn_nodes = static_cast<unsigned int>(sources.size());
			if (sources.empty())
			{
				return traffic;
			}

			std::vector<std::uint8_t> target(r, 0);
			for (const auto s : sources)
			{
				target[s] = 1;
			}

			constexpr auto inf = std::numeric_limits<double>::infinity();
			std::vector<double> between(r, 0.0);
			std::vector<double> dist(r), sigma(r), delta(r);
			std::vector<std::uint8_t> done(r);
			std::vector<std::vector<std::uint32_t>> pred(r);
			std::vector<std::uint32_t> order;
			order.reserve(r);

			for (const auto s : sources)
			{
				std::fill(dist.begin(), dist.end(), inf);
				std::fill(sigma.begin(), sigma.end(), 0.0);
				std::fill(delta.begin(), delta.end(), 0.0);
				std::fill(done.begin(), done.end(), std::uint8_t(0));
				for (auto& p : pred)
				{
					p.clear();
				}
				order.clear();

				dist[s] = 0.0;
				sigma[s] = 1.0;
				using entry = std::pair<double, std::uint32_t>;
				std::priority_queue<entry, std::vector<entry>, std::greater<entry>> heap;
				heap.emplace(0.0, s);

				while (!heap.empty())
				{
					const auto [d, u] = heap.top();
					heap.pop();
					if (done[u] || d > dist[u])
					{
						continue;
					}
					done[u] = 1;
					order.push_back(u);

					for (const auto& [v, w] : g.out[u])
					{
						const auto nd = d + w;
						if (nd < dist[v] - 1e-6)
						{
							dist[v] = nd;
							heap.emplace(nd, v);
							pred[v].assign(1, u);
							sigma[v] = sigma[u];
						}
						else if (std::abs(nd - dist[v]) <= 1e-6 && !done[v])
						{
							pred[v].push_back(u);
							sigma[v] += sigma[u];
						}
					}
				}

				for (auto it = order.rbegin(); it != order.rend(); ++it)
				{
					const auto w = *it;
					const auto add = target[w] ? 1.0 : 0.0;
					for (const auto v : pred[w])
					{
						if (sigma[w] != 0.0)
						{
							delta[v] += sigma[v] / sigma[w] * (add + delta[w]);
						}
					}
					if (w != s)
					{
						between[w] += delta[w];
					}
				}
			}

			const auto most = *std::max_element(between.begin(), between.end());
			if (most <= 0.0)
			{
				return traffic;
			}
			for (std::size_t i = 0; i < r; i++)
			{
				const auto v = std::floor(between[i] / most * 255.0 + 0.5);
				traffic[i] = static_cast<std::uint8_t>(std::min(255.0, v));
			}
			return traffic;
		}
	}

	bool strip(PathData* asset, zone_memory* mem, unsigned int* removed_zone_nodes, std::string* error)
	{
		*removed_zone_nodes = 0;
		const auto n = asset->nodeCount;
		const auto z = asset->zoneCount > 0 ? static_cast<unsigned int>(asset->zoneCount) : 0u;
		if (z > n)
		{
			*error = utils::string::va("zoneCount %u exceeds nodeCount %u", z, n);
			return false;
		}

		const auto r = n - z;
		for (auto i = r; i < n; i++)
		{
			if (asset->nodes[i].constant.type != NODE_ERROR)
			{
				*error = utils::string::va("node %u of the last %u (the zone nodes) has type %u, not 0", i, z, asset->nodes[i].constant.type);
				return false;
			}
		}

		// a regular node never links to a zone node in IW's data; drop any such link
		for (auto i = 0u; i < r; i++)
		{
			auto& c = asset->nodes[i].constant;
			auto keep = 0u;
			for (auto k = 0u; c.Links && k < c.totalLinkCount; k++)
			{
				keep += c.Links[k].nodeNum < r ? 1 : 0;
			}
			if (c.Links && keep != c.totalLinkCount)
			{
				auto* links = keep ? mem->allocate<pathlink_s>(keep) : nullptr;
				auto o = 0u;
				for (auto k = 0u; k < c.totalLinkCount; k++)
				{
					if (c.Links[k].nodeNum < r)
					{
						links[o++] = c.Links[k];
					}
				}
				c.Links = links;
				c.totalLinkCount = static_cast<unsigned short>(keep);
			}
		}

		// the triangle is append-only: the regular nodes' part is its first R(R-1)/2 bits
		if (asset->pathVis && z)
		{
			const auto bytes = triangle_bytes(r);
			if (static_cast<std::uint64_t>(asset->visBytes) < bytes)
			{
				*error = utils::string::va("pathVis is %d bytes, too small for %u nodes", asset->visBytes, r);
				return false;
			}
			auto* vis = bytes ? mem->allocate<unsigned char>(bytes) : nullptr;
			if (vis)
			{
				std::memcpy(vis, asset->pathVis, bytes);
				const auto bits = triangle_bits(r);
				if (bits & 7)
				{
					vis[bytes - 1] &= static_cast<unsigned char>((1u << (bits & 7)) - 1);
				}
			}
			asset->pathVis = vis;
			asset->visBytes = static_cast<int>(bytes);
		}

		asset->nodeCount = r;
		asset->zoneCount = 0;
		asset->pathZones = nullptr;
		asset->zonesBytes = 0;
		asset->pathExposure = nullptr;
		asset->exposureBytes = 0;
		asset->pathNoPeekVis = nullptr;
		asset->noPeekVisBytes = 0;
		asset->pathDynStates = nullptr;
		asset->dynStatesBytes = 0;
		*removed_zone_nodes = z;
		return true;
	}

	bool build(PathData* asset, const std::vector<std::array<double, 3>>& spawns, const cm_trace::world* world,
		zone_memory* mem, report* out, std::string* error, const trace_settings& settings)
	{
		const std::size_t r = asset->nodeCount;
		if (asset->zoneCount != 0)
		{
			*error = "the input still has zones (strip it first)";
			return false;
		}
		if (r < 2)
		{
			*error = utils::string::va("%zu nodes", r);
			return false;
		}
		if (!asset->pathVis || static_cast<std::uint64_t>(asset->visBytes) != triangle_bytes(r))
		{
			*error = utils::string::va("pathVis is %d bytes; %zu nodes need IW6's %llu-byte triangle", asset->visBytes, r, triangle_bytes(r));
			return false;
		}

		const auto g = read_graph(asset);
		const auto vis = read_vis(asset->pathVis, r);

		// zones; a bigger merge size if a huge graph needs more than 254
		unsigned int z = 0;
		auto min_size = kZoneMinSize;
		auto zone = grow_zones(g, vis, min_size, &z);
		while (z > kMaxZones)
		{
			// 2026-10-08 (S1 review): bounded - a merge size past the node count merges nothing
			// more, and doubling on would overflow to 0 and never end
			if (min_size > r)
			{
				*error = utils::string::va("%u zones even with a %u-node minimum zone size; pathZones holds %u", z, min_size, kMaxZones);
				return false;
			}
			min_size *= 2;
			zone = grow_zones(g, vis, min_size, &z);
		}
		if (z == 0)
		{
			*error = "no zone could be formed (no linked non-traversal node)";
			return false;
		}

		const auto n = r + z;
		if (n > kMaxNodes)
		{
			*error = utils::string::va("%zu nodes with the zone nodes, the engine takes %u", n, kMaxNodes);
			return false;
		}

		std::vector<std::vector<std::uint32_t>> members(z);
		for (std::uint32_t i = 0; i < r; i++)
		{
			if (zone[i] != kNoZone)
			{
				members[zone[i]].push_back(i);
			}
		}

		// zone nodes: the members' bounding box centre, linked to every zone a regular link
		// leads into (directed, as the regular links are)
		std::vector<std::array<float, 3>> origin(n);
		for (std::size_t i = 0; i < r; i++)
		{
			origin[i] = g.origin[i];
		}
		for (std::size_t a = 0; a < z; a++)
		{
			for (auto k = 0; k < 3; k++)
			{
				auto lo = g.origin[members[a][0]][k];
				auto hi = lo;
				for (const auto i : members[a])
				{
					lo = std::min(lo, g.origin[i][k]);
					hi = std::max(hi, g.origin[i][k]);
				}
				origin[r + a][k] = (lo + hi) / 2.0f;
			}
		}

		std::vector<std::set<std::uint32_t>> zone_links(z);
		for (std::size_t i = 0; i < r; i++)
		{
			for (const auto& link : g.out[i])
			{
				const auto a = zone[i];
				const auto b = zone[link.first];
				if (a != kNoZone && b != kNoZone && a != b)
				{
					zone_links[a].insert(b);
				}
			}
		}

		auto* nodes = mem->allocate<pathnode_t>(n);
		std::memcpy(nodes, asset->nodes, sizeof(pathnode_t) * r);
		unsigned int link_total = 0;
		for (std::size_t a = 0; a < z; a++)
		{
			auto& c = nodes[r + a].constant;
			c.type = NODE_ERROR;   // the zone node type: Ghosts' own maps use 0
			std::memcpy(c.vLocalOrigin, origin[r + a].data(), sizeof(float[3]));
			c.wOverlapNode[0] = -1;
			c.wOverlapNode[1] = -1;

			const auto count = static_cast<unsigned int>(zone_links[a].size());
			c.totalLinkCount = static_cast<unsigned short>(count);
			c.Links = count ? mem->allocate<pathlink_s>(count) : nullptr;   // one array per node: the dumper dedupes by address
			auto k = 0u;
			for (const auto b : zone_links[a])
			{
				const auto delta_x = static_cast<double>(origin[r + b][0]) - static_cast<double>(origin[r + a][0]);
				const auto delta_y = static_cast<double>(origin[r + b][1]) - static_cast<double>(origin[r + a][1]);
				const auto delta_z = static_cast<double>(origin[r + b][2]) - static_cast<double>(origin[r + a][2]);
				c.Links[k].fDist = static_cast<float>(std::sqrt(delta_x * delta_x + delta_y * delta_y + delta_z * delta_z));
				c.Links[k].nodeNum = static_cast<unsigned short>(r + b);
				k++;
			}
			link_total += count;
		}

		// pathVis over all n nodes: the regular rows as they are, zone rows traced from the zone
		// node's point with collision (S4), else by majority - a zone sees a node when at least
		// half its members do, another zone when at least half the member pairs are visible
		const auto trace_started = std::chrono::steady_clock::now();
		std::vector<std::uint8_t> full(n * n, 0);
		for (std::size_t i = 0; i < r; i++)
		{
			std::memcpy(&full[i * n], &vis.v[i * r], r);
		}
		if (world)
		{
			// zone a writes its row and column against the regular nodes and the zones before it,
			// so no two items touch the same byte
			parallel_for(z, [&](const std::size_t a)
			{
				const auto za = r + a;
				full[za * n + za] = 1;
				const auto from = above(nodes[za], settings.eye);
				for (std::size_t j = 0; j < za; j++)
				{
					const auto seen = static_cast<std::uint8_t>(world->sight(from, above(nodes[j], settings.eye)) ? 1 : 0);
					full[za * n + j] = seen;
					full[j * n + za] = seen;
				}
			});
		}
		else
		{
			for (std::size_t a = 0; a < z; a++)
			{
				const auto za = r + a;
				full[za * n + za] = 1;
				const auto size = members[a].size();
				for (std::size_t j = 0; j < r; j++)
				{
					std::size_t count = 0;
					for (const auto k : members[a])
					{
						count += vis(k, j) ? 1 : 0;
					}
					const auto seen = static_cast<std::uint8_t>(2 * count >= size ? 1 : 0);
					full[za * n + j] = seen;
					full[j * n + za] = seen;
				}
				for (std::size_t b = 0; b < a; b++)
				{
					std::uint64_t count = 0;
					for (const auto i : members[a])
					{
						for (const auto j : members[b])
						{
							count += vis(i, j) ? 1 : 0;
						}
					}
					const auto seen = static_cast<std::uint8_t>(2 * count >= static_cast<std::uint64_t>(size) * members[b].size() ? 1 : 0);
					full[za * n + r + b] = seen;
					full[(r + b) * n + za] = seen;
				}
			}
		}

		const auto vis_bytes = triangle_bytes(n);
		auto* path_vis = mem->allocate<unsigned char>(vis_bytes);
		unsigned int vis_pairs = 0;
		for (std::size_t i = 1; i < n; i++)
		{
			const auto row = triangle_bits(i);
			for (std::size_t j = 0; j < i; j++)
			{
				if (full[i * n + j])
				{
					const auto bit = row + j;
					path_vis[bit >> 3] |= static_cast<unsigned char>(1u << (bit & 7));
					vis_pairs++;
				}
			}
		}

		// no-peek rows for the corner nodes (S4, with collision): the stand exposure below then
		// sees what the engine's no-peek query answers
		std::vector<unsigned char> nopeek;
		unsigned int nopeek_rows = 0;
		auto visible = full;
		if (world)
		{
			nopeek = trace_nopeek(nodes, n, *world, settings, &nopeek_rows);
			apply_nopeek(visible, n, nopeek.data(), nopeek.size());
		}

		// traffic, then exposure over all n nodes (zone nodes are viewers and targets, as in
		// IW's data), then the sky bits (S4, with collision; 0 without)
		unsigned int spawn_nodes = 0;
		auto traffic = compute_traffic(g, spawns, &spawn_nodes);
		traffic.resize(n, 0);   // zone nodes carry none

		const auto exposure_bytes = n * kExposureRecord + (n + 7) / 8;
		auto* exposure_data = mem->allocate<unsigned char>(exposure_bytes);
		exposure(nodes, n, visible, traffic, world, settings, exposure_data);
		if (world)
		{
			const auto sky = trace_sky(nodes, n, *world, settings);
			std::memcpy(&exposure_data[n * kExposureRecord], sky.data(), sky.size());
		}
		const auto trace_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - trace_started).count();

		auto* zones = mem->allocate<unsigned char>(n);
		for (std::size_t i = 0; i < r; i++)
		{
			zones[i] = zone[i];
		}
		for (std::size_t a = 0; a < z; a++)
		{
			zones[r + a] = static_cast<unsigned char>(a);
		}

		unsigned char* nopeek_data = nullptr;
		if (!nopeek.empty())
		{
			nopeek_data = mem->allocate<unsigned char>(nopeek.size());
			std::memcpy(nopeek_data, nopeek.data(), nopeek.size());
		}

		asset->nodes = nodes;
		asset->nodeCount = static_cast<unsigned int>(n);
		asset->zoneCount = static_cast<int>(z);
		asset->zonesBytes = static_cast<int>(n);
		asset->pathZones = zones;
		asset->pathVis = path_vis;
		asset->visBytes = static_cast<int>(vis_bytes);
		asset->pathExposure = exposure_data;
		asset->exposureBytes = static_cast<int>(exposure_bytes);
		// without collision no rows: the engine then reads pathVis (0x14037D7F0)
		asset->pathNoPeekVis = nopeek_data;
		asset->noPeekVisBytes = static_cast<int>(nopeek.size());
		asset->pathDynStates = nullptr;   // checked for NULL at 0x140379A87
		asset->dynStatesBytes = 0;

		if (out)
		{
			out->regular_nodes = static_cast<unsigned int>(r);
			out->zones = z;
			out->no_zone = static_cast<unsigned int>(std::count(zone.begin(), zone.end(), kNoZone));
			out->min_zone_size = min_size;
			out->zone_sizes.clear();
			for (const auto& m : members)
			{
				out->zone_sizes.push_back(static_cast<unsigned int>(m.size()));
			}
			out->zone_links = link_total;
			out->spawn_points = static_cast<unsigned int>(spawns.size());
			out->spawn_nodes = spawn_nodes;
			out->traffic_zero = static_cast<unsigned int>(std::count(traffic.begin(), traffic.begin() + r, std::uint8_t(0)));
			out->vis_pairs = vis_pairs;
			out->traced = world != nullptr;
			out->nopeek_rows = nopeek_rows;
			out->sky_nodes = 0;
			for (std::size_t i = 0; i < r; i++)
			{
				const auto bit = n * kExposureRecord * 8 + i;
				out->sky_nodes += (exposure_data[bit >> 3] >> (bit & 7)) & 1;
			}
			out->outdoor_zones = 0;
			for (const auto share : indoor_share(zones, r, z, &exposure_data[n * kExposureRecord]))
			{
				out->outdoor_zones += share >= 0.0 && share < kOutdoorIndoorShare ? 1 : 0;
			}
			out->trace_ms = trace_ms;
		}
		return true;
	}

	bool is_corner(const std::uint16_t type)
	{
		return type == NODE_COVER_RIGHT || type == NODE_COVER_LEFT;
	}

	std::vector<std::uint8_t> triangle_matrix(const unsigned char* tri, const std::size_t n)
	{
		std::vector<std::uint8_t> m(n * n, 0);
		for (std::size_t i = 0; i < n; i++)
		{
			m[i * n + i] = 1;
			const auto row = triangle_bits(i);
			for (std::size_t j = 0; j < i; j++)
			{
				const auto bit = row + j;
				if ((tri[bit >> 3] >> (bit & 7)) & 1)
				{
					m[i * n + j] = 1;
					m[j * n + i] = 1;
				}
			}
		}
		return m;
	}

	void apply_nopeek(std::vector<std::uint8_t>& matrix, const std::size_t n, const unsigned char* nopeek, const std::size_t bytes)
	{
		if (!nopeek || bytes < 2 * n)
		{
			return;
		}
		const auto stride = n / 8 + 1;
		std::vector<const unsigned char*> row(n, nullptr);
		for (std::size_t i = 0; i < n; i++)
		{
			std::int16_t index;
			std::memcpy(&index, &nopeek[2 * i], sizeof(index));
			if (index >= 0 && 2 * n + (static_cast<std::size_t>(index) + 1) * stride <= bytes)
			{
				row[i] = &nopeek[2 * n + static_cast<std::size_t>(index) * stride];
			}
		}
		// (a, b): a's row when a has one, else b's row at a - so first every column of a node
		// with a row, then every row of one (r13 pathdata_skeptic a6.py, exact on IW's exposure)
		for (std::size_t j = 0; j < n; j++)
		{
			if (row[j])
			{
				for (std::size_t a = 0; a < n; a++)
				{
					matrix[a * n + j] = (row[j][a >> 3] >> (a & 7)) & 1;
				}
			}
		}
		for (std::size_t i = 0; i < n; i++)
		{
			if (row[i])
			{
				for (std::size_t b = 0; b < n; b++)
				{
					matrix[i * n + b] = (row[i][b >> 3] >> (b & 7)) & 1;
				}
			}
		}
		for (std::size_t i = 0; i < n; i++)
		{
			matrix[i * n + i] = 1;
		}
	}

	std::vector<unsigned char> trace_nopeek(const pathnode_t* nodes, const std::size_t n, const cm_trace::world& world,
		const trace_settings& settings, unsigned int* rows)
	{
		const auto stride = n / 8 + 1;
		std::vector<std::uint32_t> corners;
		for (std::size_t i = 0; i < n; i++)
		{
			if (is_corner(nodes[i].constant.type))
			{
				corners.push_back(static_cast<std::uint32_t>(i));
			}
		}
		// the row index is a s16
		if (corners.size() > 0x7FFF)
		{
			corners.resize(0x7FFF);
		}

		std::vector<unsigned char> block(2 * n + corners.size() * stride, 0);
		for (std::size_t i = 0; i < n; i++)
		{
			const std::int16_t none = -1;
			std::memcpy(&block[2 * i], &none, sizeof(none));
		}
		for (std::size_t k = 0; k < corners.size(); k++)
		{
			const auto index = static_cast<std::int16_t>(k);
			std::memcpy(&block[2 * static_cast<std::size_t>(corners[k])], &index, sizeof(index));
		}

		parallel_for(corners.size(), [&](const std::size_t k)
		{
			const auto i = corners[k];
			auto* row = &block[2 * n + k * stride];
			const auto from = above(nodes[i], settings.eye);
			for (std::size_t j = 0; j < n; j++)
			{
				if (j == i || world.sight(from, above(nodes[j], settings.eye)))
				{
					row[j >> 3] |= static_cast<unsigned char>(1u << (j & 7));
				}
			}
		});

		if (rows)
		{
			*rows = static_cast<unsigned int>(corners.size());
		}
		return block;
	}

	std::vector<unsigned char> trace_sky(const pathnode_t* nodes, const std::size_t n, const cm_trace::world& world,
		const trace_settings& settings)
	{
		std::vector<std::uint8_t> outdoors(n, 0);
		parallel_for(n, [&](const std::size_t i)
		{
			outdoors[i] = world.sky(above(nodes[i], settings.sky), settings.sky_tilt) ? 1 : 0;
		});
		std::vector<unsigned char> bits((n + 7) / 8, 0);
		for (std::size_t i = 0; i < n; i++)
		{
			if (outdoors[i])
			{
				bits[i >> 3] |= static_cast<unsigned char>(1u << (i & 7));
			}
		}
		return bits;
	}

	void exposure(const pathnode_t* nodes, const std::size_t n, const std::vector<std::uint8_t>& visible,
		const std::vector<std::uint8_t>& traffic, const cm_trace::world* world, const trace_settings& settings,
		unsigned char* records)
	{
		parallel_for(n, [&](const std::size_t i)
		{
			const auto& oi = nodes[i].constant.vLocalOrigin;
			std::array<unsigned int, 8> stand{};
			std::array<std::uint64_t, 8> traffic_sum{};
			// the targets, for the traced blocks: steps, sector, node
			std::vector<std::array<std::uint32_t, 3>> seen;
			for (std::size_t j = 0; j < n; j++)
			{
				if (j == i || !visible[i * n + j])
				{
					continue;
				}
				// float differences first, as the untraced layer was compiled (byte-identical output)
				const auto& oj = nodes[j].constant.vLocalOrigin;
				const auto fx = oj[0] - oi[0];
				const auto fy = oj[1] - oi[1];
				const auto fz = oj[2] - oi[2];
				const auto delta_x = static_cast<double>(fx);
				const auto delta_y = static_cast<double>(fy);
				const auto delta_z = static_cast<double>(fz);
				const auto s = sector_of(delta_x, delta_y);
				const auto steps = static_cast<unsigned int>(std::min(255.0,
					std::ceil(std::sqrt(delta_x * delta_x + delta_y * delta_y + delta_z * delta_z) / 100.0)));
				stand[s] = std::max(stand[s], steps);
				traffic_sum[s] += traffic[j];
				if (world)
				{
					seen.push_back({steps, s, static_cast<std::uint32_t>(j)});
				}
			}

			// crouch / prone: the farthest target per sector a ray from that height reaches; the
			// farthest first, so a sector stops tracing at its first clear ray
			auto crouch = stand;
			auto prone = stand;
			if (world)
			{
				crouch.fill(0);
				prone.fill(0);
				std::sort(seen.begin(), seen.end(), [](const auto& a, const auto& b)
				{
					return a[0] != b[0] ? a[0] > b[0] : a[2] < b[2];
				});
				const auto from_crouch = above(nodes[i], settings.crouch);
				const auto from_prone = above(nodes[i], settings.prone);
				for (const auto& [steps, s, j] : seen)
				{
					if (steps <= crouch[s] && steps <= prone[s])
					{
						continue;
					}
					const auto to = above(nodes[j], settings.eye);
					if (steps > crouch[s] && world->sight(from_crouch, to))
					{
						crouch[s] = steps;
					}
					if (steps > prone[s] && world->sight(from_prone, to))
					{
						prone[s] = steps;
					}
				}
			}

			auto* record = &records[i * kExposureRecord];
			for (auto s = 0u; s < 8; s++)
			{
				record[s] = static_cast<unsigned char>(stand[s]);
				record[8 + s] = static_cast<unsigned char>(crouch[s]);
				record[16 + s] = static_cast<unsigned char>(prone[s]);
				const auto weighted = std::floor(kTrafficExposureScale * static_cast<double>(traffic_sum[s]) + 0.5);
				record[24 + s] = static_cast<unsigned char>(std::min(255.0, weighted));
			}
			record[32] = traffic[i];
		});
	}

	std::vector<double> indoor_share(const unsigned char* zones, const std::size_t r, const unsigned int zone_count,
		const unsigned char* sky)
	{
		std::vector<std::uint64_t> members(zone_count, 0), indoors(zone_count, 0);
		for (std::size_t i = 0; i < r; i++)
		{
			const auto z = zones[i];
			if (z >= zone_count)
			{
				continue;
			}
			members[z]++;
			indoors[z] += !sky || !((sky[i >> 3] >> (i & 7)) & 1) ? 1 : 0;
		}
		std::vector<double> share(zone_count, -1.0);
		for (unsigned int z = 0; z < zone_count; z++)
		{
			if (members[z])
			{
				share[z] = static_cast<double>(indoors[z]) / static_cast<double>(members[z]);
			}
		}
		return share;
	}
}
