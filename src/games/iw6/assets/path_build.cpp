#include <std_include.hpp>
#include "path_build.hpp"

#include <utils/io.hpp>

#include <atomic>
#include <deque>
#include <numbers>
#include <thread>

// 2026-10-08. See path_build.hpp. Numbers this relies on, measured on the 7 stock _path dumps
// (chasm, dome_ns, favela_iw6, frag, prisonbreak, strikezone, warhawk; scratchpad r13 / r14):
//   - traversals: a NEGOTIATION_BEGIN has exactly one negotiation link, to its END, and the
//     END rarely links back (33 of 1059). Up moves start low (jump_up_40 rise 9-80, median 42;
//     jump_up_80 38-170, median 70; step_up 16-68; ladder_up 77-294 over 28-73 units), down
//     moves start high (jump_down -16..-246; jump_down_40 -16..-77 over 104-106 units;
//     jump_down_80 -42..-239). BEGIN and END face the BEGIN -> END direction (100% / 89-100%
//     within 20 degrees). Both carry spawnflags 0x8000 (95% / 82%). BEGIN's targetname is
//     "traverse" and its target the END's targetname.
//   - regular links store the 2D distance as fDist.
//   - the kd-tree: a node set becomes a leaf when it has fewer than 4 nodes or spans 192 units
//     or less on both axes; otherwise it splits on its longer axis at the middle of its extent
//     (float arithmetic), child[0] taking the nodes below the split, by a two-sided in-place
//     partition of the index list; the array index is taken on entry and child[1] is built
//     first. Rebuilt this way from the regular nodes, mp_dome_ns, mp_prisonbreak and mp_chasm
//     come out identical to IW's trees element for element (383 / 795 / 819 elements, leaf
//     order included); the other four differ in a few splits.
//   - sight between nodes: eye points 64 units up, contents 0x1001, the world's collision only
//     (cm_trace.hpp: 99.63-99.99% against IW's pathVis).

namespace zonetool::iw6::path_build
{
	namespace
	{
		// --- walking ---------------------------------------------------------------------
		// A link is walked in kWalkStep steps along the straight line: at each step the floor
		// is probed from a step height above the current one (a higher floor, or a wall, starts
		// the probe inside a brush), a drop of more than a step stops the walk too (stairs never
		// drop more per 8 units; a ledge is a jump down), and two body rays - over a step, and
		// below crouch height so crouch passages pass - must clear the way, centred or on both
		// sides at once (a player is 30 units wide, so a gap under 20 stops it).
		constexpr double kWalkStep = 8.0;
		constexpr double kStepHeight = 18.0;     // IW's stepsize
		constexpr double kProbeLift = 0.5;
		constexpr double kWalkDrop = kStepHeight + kProbeLift;
		constexpr double kMaxFall = 320.0;
		constexpr double kKneeHeight = 20.0;
		constexpr double kChestHeight = 44.0;    // crouching players are 50 tall
		constexpr double kHalfWidth = 10.0;
		// IW's steepest walkable floor is 0.7; a face a little steeper under part of a 30-unit
		// player box still walks (Bot Warfare links slopes of 0.66-0.70 both ways)
		constexpr double kWalkNormal = 0.65;
		constexpr double kCrackWidth = 24.0;     // a gap this narrow is stepped over (a player is 30 wide)
		constexpr double kLevelTolerance = 24.0; // a walk that arrives this far off the end's height went under or over it

		// --- traversals --------------------------------------------------------------------
		// A link whose walks stop on both sides becomes a traversal when the two stops are at
		// most kMaxGap apart. What kind follows from the height between them and what the walks
		// ran into (BW's "climb" waypoints, mantle brushes, ladder surfaces), never from the
		// height between the waypoints alone (stairs and ramps walk).
		constexpr double kMaxGap = 128.0;
		constexpr double kJumpRise = 44.0;       // Ghosts jumps 39 units (alt_jump_height); higher needs a mantle
		constexpr double kStepUpRise = 30.0;
		constexpr double kJumpUp40Rise = 64.0;
		constexpr double kMaxMantle = 110.0;     // jump_up_80, stock 90th percentile
		constexpr double kMaxLadder = 320.0;
		constexpr double kSafeDrop = 200.0;      // stock jump_down / jump_down_80 drop up to 239-246
		constexpr double kJumpDown40Drop = 64.0;
		constexpr double kJumpDownGap = 64.0;    // jump_down lands 46 units out, jump_down_40 106
		constexpr double kWallHopMax = 56.0;     // obstacle above the higher side, wall_hop / window_over_40
		constexpr double kWallHopHeadroom = 40.0;
		constexpr double kBackOff = 16.0;        // the second node on each side of a traversal
		constexpr int kSurfaceLadder = 0x8;

		// --- graph -------------------------------------------------------------------------
		constexpr double kDensify = 128.0;       // longest plain link after densifying
		constexpr double kReconnectRadius = 384.0;
		constexpr std::size_t kReconnectTries = 48;
		constexpr double kAnchorDistance = 128.0; // a target farther than this from the graph gets an anchor node
		constexpr double kAnchorLinkRadius = 512.0;
		constexpr std::size_t kAnchorTries = 12;
		constexpr double kSnapUp = 32.0;         // floor probe for a waypoint: from this far above its origin
		constexpr double kSnapDown = 96.0;
		constexpr double kSnapTolerance = 24.0;  // a floor farther from the waypoint is another floor (a brush entity's)
		constexpr double kTargetSnapUp = 16.0;
		constexpr double kTargetSnapDown = 256.0;
		constexpr double kOverlapRadius = 30.0;  // wOverlapNode: linked nodes this close (stock median 18-24)

		// --- the engine's nearest-node search (GetZoneNearest 0x14037FB20 -> 0x14037B9F0) -----
		constexpr double kCoverRadius = 192.0;   // float at 0x14086C88C
		constexpr int kNearestNodeMask = 0x2820015;
		constexpr double kCoverEye = 32.0;

		// --- Domination flags (bot_pick_random_point_from_set over the nodes in the trigger) ---
		constexpr double kFlagHeight = 100.0;
		constexpr std::size_t kFlagMinNodes = 2;

		// --- node data ---------------------------------------------------------------------
		constexpr double kEyeHeight = 64.0;
		constexpr double kStandHeight = 70.0;
		constexpr double kCrouchHeight = 50.0;
		constexpr unsigned int kNoStand = 0x4;    // stance mask 0x140379DD0: &4 no stand, &8 no crouch, &0x10 no prone
		constexpr unsigned int kNoCrouch = 0x8;
		constexpr unsigned int kTraversalFlags = 0x8000;
		constexpr std::size_t kTreeLeafNodes = 4;
		constexpr float kTreeLeafExtent = 192.0f;

		// -----------------------------------------------------------------------------------

		double dist2(const vec3& a, const vec3& b)
		{
			return std::hypot(a[0] - b[0], a[1] - b[1]);
		}

		double dist3(const vec3& a, const vec3& b)
		{
			return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
		}

		vec3 lifted(const vec3& p, const double height)
		{
			return {p[0], p[1], p[2] + height};
		}

		double yaw_of(const vec3& from, const vec3& to)
		{
			auto yaw = std::atan2(to[1] - from[1], to[0] - from[0]) * (180.0 / std::numbers::pi);
			if (yaw < 0.0)
			{
				yaw += 360.0;
			}
			return yaw >= 360.0 ? yaw - 360.0 : yaw;
		}

		unsigned int worker_count()
		{
			return std::clamp(std::thread::hardware_concurrency(), 1u, 32u);
		}

		template <typename Body>
		void parallel_for(const std::size_t count, Body&& body)
		{
			std::atomic<std::size_t> next{0};
			std::vector<std::thread> pool;
			const auto workers = worker_count();
			for (auto w = 0u; w < workers; w++)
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
			for (auto& t : pool)
			{
				t.join();
			}
		}

		// --- Bot Warfare text ----------------------------------------------------------------

		std::string_view trim(std::string_view text)
		{
			while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
			{
				text.remove_prefix(1);
			}
			while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
			{
				text.remove_suffix(1);
			}
			return text;
		}

		std::optional<vec3> parse_vector(std::string_view text)
		{
			const auto open = text.find('(');
			const auto close = text.find(')', open == std::string_view::npos ? 0 : open);
			if (open == std::string_view::npos || close == std::string_view::npos)
			{
				return {};
			}
			vec3 out{};
			auto body = std::string(text.substr(open + 1, close - open - 1));
			std::replace(body.begin(), body.end(), ',', ' ');
			std::istringstream in(body);
			if (!(in >> out[0] >> out[1] >> out[2]))
			{
				return {};
			}
			return out;
		}

		// --- entity text -----------------------------------------------------------------------

		// Ghosts' static ids of the keys read here (iw6_tokens.txt)
		const std::unordered_map<std::string, std::string> entity_key_ids =
		{
			{"97", "classname"}, {"642", "targetname"}, {"430", "origin"}, {"476", "radius"}, {"27658", "script_label"},
		};

		std::vector<std::unordered_map<std::string, std::string>> parse_entities(const std::string& text)
		{
			std::vector<std::unordered_map<std::string, std::string>> out;
			std::unordered_map<std::string, std::string> current;
			auto inside = false;
			std::size_t at = 0;
			while (at < text.size())
			{
				auto end = text.find('\n', at);
				if (end == std::string::npos)
				{
					end = text.size();
				}
				const auto line = trim(std::string_view(text).substr(at, end - at));
				at = end + 1;

				if (line == "{")
				{
					inside = true;
					current.clear();
					continue;
				}
				if (line == "}")
				{
					if (inside)
					{
						out.push_back(current);
					}
					inside = false;
					continue;
				}
				if (!inside || line.empty() || line.starts_with("//"))
				{
					continue;
				}

				// "key" "value" | 0 "key" "value" | <id> "value"
				std::vector<std::string> quoted;
				std::size_t q = 0;
				while ((q = line.find('"', q)) != std::string_view::npos)
				{
					const auto close = line.find('"', q + 1);
					if (close == std::string_view::npos)
					{
						break;
					}
					quoted.emplace_back(line.substr(q + 1, close - q - 1));
					q = close + 1;
				}
				const auto head = trim(line.substr(0, line.find('"')));
				if (head.empty() && quoted.size() >= 2)
				{
					current[quoted[0]] = quoted[1];
				}
				else if (head == "0" && quoted.size() >= 2)
				{
					current[quoted[0]] = quoted[1];
				}
				else if (!head.empty() && quoted.size() == 1)
				{
					const auto id = entity_key_ids.find(std::string(head));
					if (id != entity_key_ids.end())
					{
						current[id->second] = quoted[0];
					}
				}
			}
			return out;
		}

		std::optional<vec3> parse_origin(const std::string& text)
		{
			vec3 out{};
			std::istringstream in(text);
			if (!(in >> out[0] >> out[1] >> out[2]))
			{
				return {};
			}
			return out;
		}

		// --- the walk ----------------------------------------------------------------------------

		enum class stop : std::uint8_t
		{
			none,
			rise,      // the floor ahead is more than a step up (or a wall)
			hole,      // no floor ahead within kMaxFall (or a cliff of terrain)
			drop,      // the floor ahead is more than a step down
			steep,     // the floor ahead is too steep to stand on
			blocked,   // something at body height
			level,     // got there at another height (under or over the end)
		};

		const char* stop_name(const stop reason)
		{
			switch (reason)
			{
			case stop::rise: return "rise";
			case stop::hole: return "hole";
			case stop::drop: return "drop";
			case stop::steep: return "steep";
			case stop::blocked: return "blocked";
			case stop::level: return "level";
			default: return "none";
			}
		}

		struct walk_result
		{
			std::vector<vec3> samples;   // floor points from the start up to where the walk stopped
			stop reason{stop::none};
			bool reached{};
			bool mantle{};               // passed through a mantle brush on the way
			double stop_normal{};        // the floor normal's height where a steep floor stopped it
		};

		bool body_clear(const cm_trace::world& w, const vec3& from, const vec3& to, const double side_x, const double side_y)
		{
			for (const auto height : {kKneeHeight, kChestHeight})
			{
				const auto a = lifted(from, height);
				const auto b = lifted(to, height);
				if (!w.sight(a, b, cm_trace::mask_floor))
				{
					return false;
				}
				const vec3 left_a{a[0] + side_x * kHalfWidth, a[1] + side_y * kHalfWidth, a[2]};
				const vec3 left_b{b[0] + side_x * kHalfWidth, b[1] + side_y * kHalfWidth, b[2]};
				const vec3 right_a{a[0] - side_x * kHalfWidth, a[1] - side_y * kHalfWidth, a[2]};
				const vec3 right_b{b[0] - side_x * kHalfWidth, b[1] - side_y * kHalfWidth, b[2]};
				if (!w.sight(left_a, left_b, cm_trace::mask_floor) && !w.sight(right_a, right_b, cm_trace::mask_floor))
				{
					return false;
				}
			}
			return true;
		}

		walk_result walk(const cm_trace::world& w, const vec3& from, const vec3& to)
		{
			walk_result result{};
			result.samples.push_back(from);

			const auto length = dist2(from, to);
			const auto steps = std::max(1, static_cast<int>(std::ceil(length / kWalkStep)));
			auto side_x = 0.0;
			auto side_y = 0.0;
			if (length > 1e-6)
			{
				side_x = -(to[1] - from[1]) / length;
				side_y = (to[0] - from[0]) / length;
			}

			auto sample = [&](const int k)
			{
				const auto t = static_cast<double>(k) / static_cast<double>(steps);
				return std::array<double, 2>{from[0] + (to[0] - from[0]) * t, from[1] + (to[1] - from[1]) * t};
			};
			const auto crack_steps = static_cast<int>(std::ceil(kCrackWidth / (length / static_cast<double>(steps)) - 1e-9));

			auto current = from;
			auto flat = from[2];   // the last floor that was not steep
			for (auto k = 1; k <= steps; k++)
			{
				const auto [x, y] = sample(k);
				auto hit = w.first_hit({x, y, current[2] + kStepHeight + kProbeLift}, {x, y, current[2] - kMaxFall}, cm_trace::mask_floor);
				if (hit.start_solid)
				{
					result.reason = stop::rise;
					return result;
				}
				auto next = vec3{x, y, hit.position[2]};
				if (!hit.hit || current[2] - next[2] > kWalkDrop)
				{
					// a crack or gutter narrower than a player is stepped over: the floor at this
					// level within kCrackWidth ahead carries on
					auto bridged = false;
					for (auto j = k + 1; j <= std::min(steps, k + crack_steps) && !bridged; j++)
					{
						const auto [ahead_x, ahead_y] = sample(j);
						const auto across = w.first_hit({ahead_x, ahead_y, current[2] + kStepHeight + kProbeLift}, {ahead_x, ahead_y, current[2] - kWalkDrop}, cm_trace::mask_floor);
						if (across.start_solid)
						{
							break;
						}
						if (across.hit && std::abs(across.normal[2]) >= kWalkNormal)
						{
							next = {ahead_x, ahead_y, across.position[2]};
							hit = across;
							k = j;
							bridged = true;
						}
					}
					if (!bridged)
					{
						result.reason = hit.hit ? stop::drop : stop::hole;
						return result;
					}
				}
				// terrain triangles are wound either way: the floor's side does not matter. A steep
				// face is stepped over (a curb's bevel, a ramp's edge) unless it climbs more than a
				// step from the last floor that was not steep: then it is a slope players slide off
				if (std::abs(hit.normal[2]) < kWalkNormal)
				{
					if (next[2] - flat > kStepHeight)
					{
						result.reason = stop::steep;
						result.stop_normal = std::abs(hit.normal[2]);
						return result;
					}
				}
				else
				{
					flat = next[2];
				}
				if (!body_clear(w, current, next, side_x, side_y))
				{
					result.reason = stop::blocked;
					return result;
				}
				// 2026-10-08 (S3 review): a thin floor between the two body rays (a platform's lip,
				// a balcony, a table top) let the walk pass under it - the low side of a ledge
				// then reached under the high waypoint and put traversal ends where no player fits
				// (headroom 30-41 on aground, crosswalk, hillside, restrepo). Where a crouching
				// player cannot stand, the walk stops.
				if (w.clearance(next, kCrouchHeight) < kCrouchHeight)
				{
					result.reason = stop::blocked;
					return result;
				}
				if (!w.sight(lifted(current, kKneeHeight), lifted(next, kKneeHeight), cm_trace::contents_mantle))
				{
					result.mantle = true;
				}
				current = next;
				result.samples.push_back(current);
			}

			result.reached = std::abs(current[2] - to[2]) <= kLevelTolerance;
			if (!result.reached)
			{
				result.reason = stop::level;
			}
			return result;
		}

		bool walks_both_ways(const cm_trace::world& w, const vec3& a, const vec3& b, std::vector<vec3>* profile)
		{
			auto there = walk(w, a, b);
			if (!there.reached)
			{
				return false;
			}
			if (!walk(w, b, a).reached)
			{
				return false;
			}
			*profile = std::move(there.samples);
			profile->back() = b;
			return true;
		}

		double profile_length(const std::vector<vec3>& samples)
		{
			auto total = 0.0;
			for (std::size_t i = 1; i < samples.size(); i++)
			{
				total += dist2(samples[i - 1], samples[i]);
			}
			return total;
		}

		// Nodes go on the walk's floor samples, never between two: a point interpolated across a
		// step lies inside the step's brush (no headroom, a node in solid).
		std::vector<double> cumulative(const std::vector<vec3>& samples)
		{
			std::vector<double> out(samples.size(), 0.0);
			for (std::size_t i = 1; i < samples.size(); i++)
			{
				out[i] = out[i - 1] + dist2(samples[i - 1], samples[i]);
			}
			return out;
		}

		// the index of the sample nearest to offset units back from the end of samples (2D, along them)
		std::size_t sample_back(const std::vector<vec3>& samples, const double offset)
		{
			const auto along = cumulative(samples);
			const auto target = along.back() - offset;
			std::size_t best = samples.size() - 1;
			for (std::size_t i = 0; i < samples.size(); i++)
			{
				if (std::abs(along[i] - target) < std::abs(along[best] - target))
				{
					best = i;
				}
			}
			return best;
		}

		// --- the graph -------------------------------------------------------------------------

		enum class origin_kind : std::uint8_t
		{
			waypoint,
			traversal,
			densify,
			anchor,
		};

		struct gnode
		{
			vec3 pos{};
			std::uint16_t type{NODE_PATHNODE};
			std::optional<double> yaw;
			int waypoint{-1};
			origin_kind kind{origin_kind::waypoint};
			std::string targetname;
			std::string target;
			std::string animscript;
			bool floor_unknown{};   // a waypoint that kept its height: it stands on something not traced
			bool removed{};
		};

		struct gedge
		{
			std::uint32_t a{};
			std::uint32_t b{};
			std::vector<vec3> profile;   // floor points from a to b, both included
			bool removed{};
		};

		struct gneg
		{
			std::uint32_t begin{};
			std::uint32_t end{};
			std::string animscript;
			bool removed{};
		};

		struct ladder
		{
			std::size_t neg{};
			std::uint32_t low_node{};      // the BEGIN
			std::uint32_t high_node{};     // the END
			std::vector<vec3> low_side;    // floor points from the low waypoint to the foot
			std::vector<vec3> high_side;   // from the high waypoint to the lip
			vec3 low_waypoint{};           // the two ends of the Bot Warfare link (the move's direction)
			vec3 high_waypoint{};
			double rise{};
		};

		struct graph
		{
			std::vector<gnode> nodes;
			std::vector<gedge> edges;
			std::vector<gneg> negs;
			std::vector<ladder> ladders;
			unsigned int traversal_names{};

			std::uint32_t add_node(const vec3& pos, const origin_kind kind, const std::uint16_t type = NODE_PATHNODE)
			{
				gnode n{};
				n.pos = pos;
				n.kind = kind;
				n.type = type;
				this->nodes.push_back(n);
				return static_cast<std::uint32_t>(this->nodes.size() - 1);
			}

			void add_edge(const std::uint32_t a, const std::uint32_t b, std::vector<vec3> profile)
			{
				if (a == b)
				{
					return;
				}
				if (profile.size() < 2)
				{
					profile = {this->nodes[a].pos, this->nodes[b].pos};
				}
				profile.front() = this->nodes[a].pos;
				profile.back() = this->nodes[b].pos;
				gedge e{};
				e.a = a;
				e.b = b;
				e.profile = std::move(profile);
				this->edges.push_back(std::move(e));
			}

			// from / to: the Bot Warfare waypoints the move goes from and to (the direction of the
			// move); BEGIN and END lie on the line between them
			std::size_t add_traversal(const std::uint32_t begin, const std::uint32_t end, const std::string& animscript,
				const vec3& from, const vec3& to)
			{
				auto& b = this->nodes[begin];
				auto& e = this->nodes[end];
				b.type = NODE_NEGOTIATION_BEGIN;
				e.type = NODE_NEGOTIATION_END;
				b.animscript = animscript;
				// stock: BEGIN "traverse" -> target = the END's targetname
				const std::string name = utils::string::va("mw3_trav%u", this->traversal_names++);
				b.targetname = "traverse";
				b.target = name;
				e.targetname = name;
				// 2026-10-08 (S3 review): the direction of the move, not BEGIN -> END: where the
				// low side's walk reached under the high floor, a jump down's BEGIN (the lip) and END
				// (the low walk's stop) share x and y (atan2 of ~0: any yaw) or the END lies behind
				// the lip (the yaw reversed). Otherwise both give the same direction.
				const auto yaw = dist2(from, to) > 1.0 ? yaw_of(from, to) : yaw_of(b.pos, e.pos);
				b.yaw = yaw;
				e.yaw = yaw;
				gneg n{};
				n.begin = begin;
				n.end = end;
				n.animscript = animscript;
				this->negs.push_back(n);
				return this->negs.size() - 1;
			}

			// directed adjacency of what is left: plain edges both ways, traversals one way
			std::vector<std::vector<std::uint32_t>> adjacency() const
			{
				std::vector<std::vector<std::uint32_t>> out(this->nodes.size());
				for (const auto& e : this->edges)
				{
					if (!e.removed && !this->nodes[e.a].removed && !this->nodes[e.b].removed)
					{
						out[e.a].push_back(e.b);
						out[e.b].push_back(e.a);
					}
				}
				for (const auto& n : this->negs)
				{
					if (!n.removed && !this->nodes[n.begin].removed && !this->nodes[n.end].removed)
					{
						out[n.begin].push_back(n.end);
					}
				}
				return out;
			}
		};

		std::vector<std::uint8_t> reachable_from(const std::vector<std::vector<std::uint32_t>>& adj, const std::vector<std::uint32_t>& starts)
		{
			std::vector<std::uint8_t> seen(adj.size(), 0);
			std::vector<std::uint32_t> stack;
			for (const auto s : starts)
			{
				if (!seen[s])
				{
					seen[s] = 1;
					stack.push_back(s);
				}
			}
			while (!stack.empty())
			{
				const auto u = stack.back();
				stack.pop_back();
				for (const auto v : adj[u])
				{
					if (!seen[v])
					{
						seen[v] = 1;
						stack.push_back(v);
					}
				}
			}
			return seen;
		}

		std::vector<std::vector<std::uint32_t>> reversed(const std::vector<std::vector<std::uint32_t>>& adj)
		{
			std::vector<std::vector<std::uint32_t>> out(adj.size());
			for (std::uint32_t u = 0; u < adj.size(); u++)
			{
				for (const auto v : adj[u])
				{
					out[v].push_back(u);
				}
			}
			return out;
		}

		// the largest strongly connected set of live nodes (Kosaraju, iterative)
		std::vector<std::uint8_t> largest_scc(const graph& g)
		{
			const auto adj = g.adjacency();
			const auto radj = reversed(adj);
			const auto n = adj.size();
			std::vector<std::uint8_t> visited(n, 0);
			std::vector<std::uint32_t> order;
			order.reserve(n);
			for (std::uint32_t s = 0; s < n; s++)
			{
				if (visited[s] || g.nodes[s].removed)
				{
					continue;
				}
				std::vector<std::pair<std::uint32_t, std::size_t>> stack{{s, 0}};
				visited[s] = 1;
				while (!stack.empty())
				{
					auto& [u, next] = stack.back();
					if (next < adj[u].size())
					{
						const auto v = adj[u][next++];
						if (!visited[v])
						{
							visited[v] = 1;
							stack.emplace_back(v, 0);
						}
					}
					else
					{
						order.push_back(u);
						stack.pop_back();
					}
				}
			}

			std::vector<int> component(n, -1);
			std::vector<std::size_t> sizes;
			for (auto it = order.rbegin(); it != order.rend(); ++it)
			{
				if (component[*it] >= 0)
				{
					continue;
				}
				const auto id = static_cast<int>(sizes.size());
				sizes.push_back(0);
				std::vector<std::uint32_t> stack{*it};
				component[*it] = id;
				while (!stack.empty())
				{
					const auto u = stack.back();
					stack.pop_back();
					sizes[id]++;
					for (const auto v : radj[u])
					{
						if (component[v] < 0)
						{
							component[v] = id;
							stack.push_back(v);
						}
					}
				}
			}

			std::vector<std::uint8_t> out(n, 0);
			if (sizes.empty())
			{
				return out;
			}
			const auto best = static_cast<int>(std::max_element(sizes.begin(), sizes.end()) - sizes.begin());
			for (std::size_t i = 0; i < n; i++)
			{
				out[i] = component[i] == best ? 1 : 0;
			}
			return out;
		}

		// weakly connected components of the live nodes that have a link
		std::vector<int> weak_components(const graph& g, int* count)
		{
			const auto adj = g.adjacency();
			std::vector<std::vector<std::uint32_t>> both(adj.size());
			for (std::uint32_t u = 0; u < adj.size(); u++)
			{
				for (const auto v : adj[u])
				{
					both[u].push_back(v);
					both[v].push_back(u);
				}
			}
			std::vector<int> component(adj.size(), -1);
			*count = 0;
			for (std::uint32_t s = 0; s < adj.size(); s++)
			{
				if (component[s] >= 0 || g.nodes[s].removed)
				{
					continue;
				}
				const auto id = (*count)++;
				std::vector<std::uint32_t> stack{s};
				component[s] = id;
				while (!stack.empty())
				{
					const auto u = stack.back();
					stack.pop_back();
					for (const auto v : both[u])
					{
						if (component[v] < 0)
						{
							component[v] = id;
							stack.push_back(v);
						}
					}
				}
			}
			return component;
		}

		// --- link classification -------------------------------------------------------------

		struct link_report
		{
			int a{};
			int b{};
			std::string result;     // walk, traversal kinds, or why it was dropped
			std::string detail;
			double rise{};
			double gap{};
			vec3 stop_a{};          // where the walks from a and from b stopped
			vec3 stop_b{};
		};

		bool any_mantle_between(const cm_trace::world& w, const vec3& low, const vec3& high)
		{
			for (auto h = 8.0; h <= high[2] - low[2] + 40.0; h += 16.0)
			{
				if (!w.sight({low[0], low[1], low[2] + h}, {high[0], high[1], low[2] + h}, cm_trace::contents_mantle))
				{
					return true;
				}
			}
			return false;
		}

		bool ladder_between(const cm_trace::world& w, const vec3& low, const vec3& high, const double rise)
		{
			const auto length = dist2(low, high);
			if (length < 1e-6)
			{
				return false;
			}
			const auto ux = (high[0] - low[0]) / length;
			const auto uy = (high[1] - low[1]) / length;
			for (auto h = 16.0; h <= rise; h += 16.0)
			{
				const auto hit = w.first_hit({low[0], low[1], low[2] + h}, {high[0] + ux * 32.0, high[1] + uy * 32.0, low[2] + h}, cm_trace::mask_floor);
				if (hit.hit && !hit.start_solid && (hit.surface_flags & kSurfaceLadder))
				{
					return true;
				}
			}
			return false;
		}

		// a player stepping off at high lands near low: nothing at knee height between the lip and
		// the air above low, and the floor straight below that air is low's
		// (empty when clear, else what is in the way, for the report)
		std::string drop_blocked(const cm_trace::world& w, const vec3& high, const vec3& low)
		{
			const vec3 over{low[0], low[1], high[2] + kKneeHeight};
			const auto ledge = w.first_hit(lifted(high, kKneeHeight), over, cm_trace::mask_floor);
			if (ledge.hit)
			{
				return utils::string::va("%s across the ledge %.0f units out", ledge.start_solid ? "solid" : w.material_name(ledge.material),
					ledge.fraction * dist2(high, low));
			}
			const auto fall = w.first_hit(over, {low[0], low[1], low[2] - kLevelTolerance}, cm_trace::mask_floor);
			if (!fall.hit || fall.start_solid)
			{
				return "no floor below the ledge";
			}
			if (std::abs(fall.position[2] - low[2]) > kLevelTolerance)
			{
				return utils::string::va("lands on %s %.0f units above the low side", w.material_name(fall.material), fall.position[2] - low[2]);
			}
			return {};
		}

		bool drop_clear(const cm_trace::world& w, const vec3& high, const vec3& low)
		{
			return drop_blocked(w, high, low).empty();
		}

		// the top of whatever stands between two level reach points: its height above the higher
		// one, nullopt when it is a wall (taller than kWallHopMax) or a gap (no top found)
		std::optional<double> obstacle_top(const cm_trace::world& w, const vec3& a, const vec3& b)
		{
			const auto base = std::max(a[2], b[2]);
			const auto length = dist2(a, b);
			const auto steps = std::max(1, static_cast<int>(std::ceil(length / 4.0)));
			std::optional<double> top;
			for (auto k = 0; k <= steps; k++)
			{
				const auto t = static_cast<double>(k) / static_cast<double>(steps);
				const auto x = a[0] + (b[0] - a[0]) * t;
				const auto y = a[1] + (b[1] - a[1]) * t;
				const auto hit = w.first_hit({x, y, base + kWallHopMax + kProbeLift}, {x, y, base - kMaxFall}, cm_trace::mask_floor);
				if (hit.start_solid)
				{
					return {};
				}
				if (hit.hit && hit.position[2] > base + 4.0)
				{
					const auto height = hit.position[2] - base;
					if (!top || height > *top)
					{
						top = height;
						if (w.clearance(hit.position, kWallHopHeadroom) < kWallHopHeadroom)
						{
							return {};
						}
					}
				}
			}
			return top;
		}

		const char* up_animscript(const double rise)
		{
			return rise <= kStepUpRise ? "step_up" : rise <= kJumpUp40Rise ? "jump_up_40" : "jump_up_80";
		}

		const char* down_animscript(const double drop, const double gap)
		{
			if (drop > kJumpDown40Drop)
			{
				return "jump_down_80";
			}
			return gap <= kJumpDownGap ? "jump_down" : "jump_down_40";
		}

		// one side of a traversal: nodes at the given offsets back from the side's reach point,
		// chained by plain links from the side's waypoint (largest offset first)
		std::vector<std::uint32_t> side_chain(graph& g, const std::uint32_t endpoint, const std::vector<vec3>& side,
			const std::vector<double>& offsets)
		{
			std::vector<std::uint32_t> made;
			auto previous = endpoint;
			std::size_t previous_index = 0;
			for (const auto offset : offsets)
			{
				const auto index = std::max(previous_index, sample_back(side, offset));
				const auto node = g.add_node(side[index], origin_kind::traversal);
				std::vector<vec3> profile{g.nodes[previous].pos};
				for (auto i = previous_index + 1; i <= index; i++)
				{
					profile.push_back(side[i]);
				}
				if (profile.size() < 2)
				{
					profile.push_back(side[index]);
				}
				g.add_edge(previous, node, std::move(profile));
				made.push_back(node);
				previous = node;
				previous_index = index;
			}
			return made;
		}

		link_report classify(graph& g, const cm_trace::world& w, const std::vector<waypoint>& waypoints,
			const std::uint32_t a, const std::uint32_t b)
		{
			link_report rep{};
			rep.a = g.nodes[a].waypoint;
			rep.b = g.nodes[b].waypoint;

			const auto pa = g.nodes[a].pos;
			const auto pb = g.nodes[b].pos;
			auto wa = walk(w, pa, pb);
			auto wb = walk(w, pb, pa);
			if (wa.reached && wb.reached)
			{
				auto profile = std::move(wa.samples);
				g.add_edge(a, b, std::move(profile));
				rep.result = "walk";
				return rep;
			}
			if (wa.reached || wb.reached)
			{
				rep.result = "dropped";
				const auto& failed = wa.reached ? wb : wa;
				rep.detail = utils::string::va("one way only (the other way: %s", stop_name(failed.reason));
				rep.detail += failed.reason == stop::steep ? utils::string::va(", normal %.2f)", failed.stop_normal) : ")";
				return rep;
			}

			const auto ra = wa.samples.back();
			const auto rb = wb.samples.back();
			rep.stop_a = ra;
			rep.stop_b = rb;
			const auto length = dist2(pa, pb);
			const auto along_a = profile_length(wa.samples);
			const auto along_b = profile_length(wb.samples);
			rep.detail = utils::string::va("stops: %s / %s", stop_name(wa.reason), stop_name(wb.reason));
			if (wa.reason == stop::steep || wb.reason == stop::steep)
			{
				rep.detail += utils::string::va(" (normal %.2f / %.2f)", wa.stop_normal, wb.stop_normal);
			}
			if (along_a + along_b > length + kWalkStep)
			{
				rep.result = "dropped";
				rep.detail += ", the walks pass each other (different levels)";
				return rep;
			}

			const auto gap = dist2(ra, rb);
			rep.gap = gap;
			if (gap > kMaxGap)
			{
				rep.result = "dropped";
				rep.detail += utils::string::va(", %.0f units between the stops", gap);
				return rep;
			}

			const auto a_low = ra[2] <= rb[2];
			const auto low_node = a_low ? a : b;
			const auto high_node = a_low ? b : a;
			const auto& low_side = a_low ? wa.samples : wb.samples;
			const auto& high_side = a_low ? wb.samples : wa.samples;
			const auto low = low_side.back();
			const auto high = high_side.back();
			const auto low_waypoint = a_low ? pa : pb;
			const auto high_waypoint = a_low ? pb : pa;
			const auto rise = high[2] - low[2];
			rep.rise = rise;

			// 2026-10-08 (S3 review): a high waypoint that kept its height stands on something the
			// tracer does not see (a static model, a brush entity). When the low side's walk got all
			// the way under it, it ran into that object unseen: the low side's traversal nodes - a
			// jump down's END right under the waypoint above all - would lie inside it (aground
			// 2, burn 1, restrepo 2; each such waypoint's other links fail one way, so it was a
			// dead-end perch, or reached from its other side)
			if (g.nodes[high_node].floor_unknown && (a_low ? wa : wb).reason == stop::level)
			{
				rep.result = "dropped";
				rep.detail += ", the high waypoint stands on something not traced (it kept its height) and the low side's walk ran under it";
				return rep;
			}

			const auto climb = (g.nodes[a].waypoint >= 0 && waypoints[g.nodes[a].waypoint].type == "climb") ||
				(g.nodes[b].waypoint >= 0 && waypoints[g.nodes[b].waypoint].type == "climb");
			const auto mantle = wa.mantle || wb.mantle || any_mantle_between(w, low, high);
			const auto is_ladder = rise > kJumpRise && ladder_between(w, low, high, rise);
			const auto evidence = std::string(climb ? " bw-climb" : "") + (mantle ? " mantle" : "") + (is_ladder ? " ladder" : "");
			rep.detail += evidence.empty() ? "" : "," + evidence;

			if (rise <= kStepHeight + kProbeLift)
			{
				const auto top = obstacle_top(w, low, high);
				if (!top)
				{
					rep.result = "dropped";
					rep.detail += ", a wall or a gap between level floors";
					return rep;
				}
				if (*top > kJumpRise && !mantle && !climb)
				{
					rep.result = "dropped";
					rep.detail += utils::string::va(", a %.0f-unit obstacle without a mantle", *top);
					return rep;
				}
				// a hop each way
				const auto a_side = side_chain(g, a, wa.samples, {kBackOff, 0.0});
				const auto b_side = side_chain(g, b, wb.samples, {kBackOff, 0.0});
				g.add_traversal(a_side[0], b_side[1], "wall_hop", pa, pb);
				g.add_traversal(b_side[0], a_side[1], "wall_hop", pb, pa);
				rep.result = "wall_hop";
				rep.detail += utils::string::va(", obstacle %.0f", *top);
				return rep;
			}

			if (rise <= kMaxMantle && !is_ladder)
			{
				if (rise > kJumpRise && !mantle && !climb)
				{
					rep.result = "dropped";
					rep.detail += utils::string::va(", %.0f up without a mantle brush or a Bot Warfare climb", rise);
					return rep;
				}
				// 2026-10-08 (S3 review): a ledge's high side ends at its lip (62 of the 63 traversal links on
				// the seven maps stop on a drop there). A high side stopped by something higher
				// stands on the far side of an obstacle taller than both ends - a rock to go over,
				// not a ledge to climb onto (Six 87-88: a jump_up_80 122 units across a ridge)
				if (const auto high_reason = (a_low ? wb : wa).reason; high_reason == stop::rise || high_reason == stop::blocked)
				{
					rep.result = "dropped";
					rep.detail += utils::string::va(", the high side's walk stopped on a %s, not at a lip: an obstacle between, %.0f up", stop_name(high_reason), rise);
					return rep;
				}
				// up: BEGIN low -> END high; down: BEGIN high -> END low, where nothing on the
				// ledge (a railing, a parapet) stands in the way of stepping off it
				const auto low_nodes = side_chain(g, low_node, low_side, {kBackOff, 0.0});
				const auto high_nodes = side_chain(g, high_node, high_side, {kBackOff, 0.0});
				const std::string up = up_animscript(rise);
				g.add_traversal(low_nodes[0], high_nodes[0], up, low_waypoint, high_waypoint);
				// the landing: back from the foot of the ledge, where a player stepping off comes down
				const auto landing = low_side[sample_back(low_side, kBackOff)];
				if (const auto blocked = drop_blocked(w, high, landing); !blocked.empty())
				{
					rep.result = up + " (up only)";
					rep.detail += ", the way down is blocked: " + blocked;
					return rep;
				}
				const std::string down = down_animscript(rise, gap);
				g.add_traversal(high_nodes[1], low_nodes[1], down, high_waypoint, low_waypoint);
				rep.result = up + " + " + down;
				return rep;
			}

			if ((is_ladder || climb) && rise <= kMaxLadder)
			{
				const auto low_nodes = side_chain(g, low_node, low_side, {0.0});
				const auto high_nodes = side_chain(g, high_node, high_side, {kBackOff});
				ladder record{};
				record.neg = g.add_traversal(low_nodes[0], high_nodes[0], "ladder_up", low_waypoint, high_waypoint);
				record.low_node = low_nodes[0];
				record.high_node = high_nodes[0];
				record.low_side = low_side;
				record.high_side = high_side;
				record.low_waypoint = low_waypoint;
				record.high_waypoint = high_waypoint;
				record.rise = rise;
				g.ladders.push_back(std::move(record));
				rep.result = "ladder_up";
				return rep;
			}

			if (rise <= kSafeDrop && drop_clear(w, high, low_side[sample_back(low_side, kBackOff)]))
			{
				const auto low_nodes = side_chain(g, low_node, low_side, {0.0});
				const auto high_nodes = side_chain(g, high_node, high_side, {0.0});
				const std::string down = down_animscript(rise, gap);
				g.add_traversal(high_nodes[0], low_nodes[0], down, high_waypoint, low_waypoint);
				rep.result = down + " (down only)";
				return rep;
			}

			rep.result = "dropped";
			rep.detail += utils::string::va(", %.0f up: neither a mantle, a ladder nor a safe drop", rise);
			return rep;
		}

		// --- densify / link helpers ------------------------------------------------------------

		// splits every live plain edge longer than kDensify into equal parts along its floor
		// profile, the new nodes on the profile's samples nearest the even split points
		unsigned int densify(graph& g)
		{
			unsigned int made = 0;
			const auto count = g.edges.size();
			for (std::size_t i = 0; i < count; i++)
			{
				if (g.edges[i].removed)
				{
					continue;
				}
				const auto profile = g.edges[i].profile;
				const auto along = cumulative(profile);
				const auto length = along.back();
				// a cut lands on the floor sample nearest its even split point, up to half a walk
				// step off at either end of a part: aiming a step short keeps every part <= kDensify
				const auto parts = static_cast<int>(std::ceil(length / (kDensify - kWalkStep) - 1e-9));
				if (parts <= 1 || profile.size() < 3)
				{
					continue;
				}
				const auto from = g.edges[i].a;
				const auto to = g.edges[i].b;

				// split samples: strictly inside the profile and increasing
				std::vector<std::size_t> cuts;
				std::size_t last = 0;
				for (auto part = 1; part < parts; part++)
				{
					const auto target = length * static_cast<double>(part) / static_cast<double>(parts);
					auto best = last + 1;
					for (auto k = last + 1; k + 1 < profile.size(); k++)
					{
						if (std::abs(along[k] - target) < std::abs(along[best] - target))
						{
							best = k;
						}
					}
					if (best <= last || best + 1 >= profile.size())
					{
						continue;
					}
					cuts.push_back(best);
					last = best;
				}
				if (cuts.empty())
				{
					continue;
				}
				g.edges[i].removed = true;

				auto previous = from;
				std::size_t start = 0;
				cuts.push_back(profile.size() - 1);
				for (std::size_t c = 0; c < cuts.size(); c++)
				{
					const auto cut = cuts[c];
					std::uint32_t next{};
					if (c + 1 == cuts.size())
					{
						next = to;
					}
					else
					{
						next = g.add_node(profile[cut], origin_kind::densify);
						g.nodes[next].yaw = yaw_of(g.nodes[from].pos, g.nodes[to].pos);
						made++;
					}
					std::vector<vec3> piece(profile.begin() + static_cast<std::ptrdiff_t>(start), profile.begin() + static_cast<std::ptrdiff_t>(cut) + 1);
					g.add_edge(previous, next, std::move(piece));
					previous = next;
					start = cut;
				}
			}
			return made;
		}

		std::optional<vec3> snap_target(const cm_trace::world& w, const vec3& origin)
		{
			const auto hit = w.first_hit(lifted(origin, kTargetSnapUp), lifted(origin, -kTargetSnapDown), cm_trace::mask_floor);
			if (!hit.hit || hit.start_solid)
			{
				return {};
			}
			return vec3{origin[0], origin[1], hit.position[2]};
		}

		bool node_sees(const cm_trace::world& w, const vec3& point, const vec3& node)
		{
			return w.sight(lifted(point, kCoverEye), lifted(node, kCoverEye), kNearestNodeMask);
		}

		// live nodes of the main component (or any live linked node when main is empty) by distance
		std::vector<std::pair<double, std::uint32_t>> nearest_nodes(const graph& g, const vec3& point, const double radius,
			const std::vector<std::uint8_t>* within)
		{
			std::vector<std::pair<double, std::uint32_t>> out;
			for (std::uint32_t i = 0; i < g.nodes.size(); i++)
			{
				if (g.nodes[i].removed || (within && !(*within)[i]))
				{
					continue;
				}
				const auto d = dist3(g.nodes[i].pos, point);
				if (d <= radius)
				{
					out.emplace_back(d, i);
				}
			}
			std::sort(out.begin(), out.end());
			return out;
		}

		// links a new node at point to up to two nodes it walks to and back from; false (and the
		// node removed) when none
		bool anchor_at(graph& g, const cm_trace::world& w, const vec3& point, const std::vector<std::uint8_t>& main,
			std::uint32_t* made)
		{
			const auto candidates = nearest_nodes(g, point, kAnchorLinkRadius, &main);
			const auto node = g.add_node(point, origin_kind::anchor);
			auto linked = 0;
			for (std::size_t k = 0; k < candidates.size() && k < kAnchorTries && linked < 2; k++)
			{
				const auto other = candidates[k].second;
				if (g.nodes[other].type == NODE_NEGOTIATION_BEGIN || g.nodes[other].type == NODE_NEGOTIATION_END)
				{
					continue;
				}
				std::vector<vec3> profile;
				if (walks_both_ways(w, point, g.nodes[other].pos, &profile))
				{
					g.add_edge(node, other, std::move(profile));
					if (!g.nodes[node].yaw)
					{
						g.nodes[node].yaw = yaw_of(point, g.nodes[other].pos);
					}
					linked++;
				}
			}
			if (!linked)
			{
				g.nodes[node].removed = true;
				return false;
			}
			*made = node;
			return true;
		}

		// --- kd-tree ---------------------------------------------------------------------------

		struct tree_builder
		{
			const std::vector<std::array<float, 3>>* origin{};
			std::vector<std::uint16_t> order;
			std::vector<pathnode_tree_t>* out{};
			std::vector<std::pair<std::size_t, std::size_t>> leaves; // element -> range in order

			std::size_t build(const std::size_t lo, const std::size_t hi)
			{
				const auto me = this->out->size();
				this->out->emplace_back();
				this->leaves.emplace_back(0, 0);

				auto min_x = std::numeric_limits<float>::max(), max_x = -std::numeric_limits<float>::max();
				auto min_y = min_x, max_y = max_x;
				for (auto i = lo; i < hi; i++)
				{
					const auto& p = (*this->origin)[this->order[i]];
					min_x = std::min(min_x, p[0]);
					max_x = std::max(max_x, p[0]);
					min_y = std::min(min_y, p[1]);
					max_y = std::max(max_y, p[1]);
				}
				const float extent_x = max_x - min_x;
				const float extent_y = max_y - min_y;
				if (hi - lo < kTreeLeafNodes || std::max(extent_x, extent_y) <= kTreeLeafExtent)
				{
					(*this->out)[me].axis = -1;
					(*this->out)[me].dist = 0.0f;
					this->leaves[me] = {lo, hi};
					return me;
				}

				const auto axis = extent_x >= extent_y ? 0 : 1;
				const float split = ((axis == 0 ? min_x : min_y) + (axis == 0 ? max_x : max_y)) * 0.5f;
				auto below = [&](const std::size_t i)
				{
					return (*this->origin)[this->order[i]][axis] < split;
				};

				// two-sided in-place partition (the order IW's leaves come out in)
				auto left = static_cast<std::ptrdiff_t>(lo);
				auto right = static_cast<std::ptrdiff_t>(hi) - 1;
				for (;;)
				{
					while (left <= right && below(static_cast<std::size_t>(left)))
					{
						left++;
					}
					while (left <= right && !below(static_cast<std::size_t>(right)))
					{
						right--;
					}
					if (left >= right)
					{
						break;
					}
					std::swap(this->order[static_cast<std::size_t>(left)], this->order[static_cast<std::size_t>(right)]);
					left++;
					right--;
				}
				const auto mid = static_cast<std::size_t>(left);

				const auto upper = this->build(mid, hi);
				const auto lower = this->build(lo, mid);
				(*this->out)[me].axis = axis;
				(*this->out)[me].dist = split;
				// children are filled in as indices here, pointers once the array is final
				(*this->out)[me].u.child[0] = reinterpret_cast<pathnode_tree_t*>(lower);
				(*this->out)[me].u.child[1] = reinterpret_cast<pathnode_tree_t*>(upper);
				return me;
			}
		};

		void build_tree(PathData* asset, const unsigned int regular, zone_memory* mem)
		{
			std::vector<std::array<float, 3>> origin(regular);
			for (auto i = 0u; i < regular; i++)
			{
				std::memcpy(origin[i].data(), asset->nodes[i].constant.vLocalOrigin, sizeof(float[3]));
			}
			std::vector<pathnode_tree_t> elements;
			tree_builder builder{};
			builder.origin = &origin;
			builder.out = &elements;
			builder.order.resize(regular);
			for (auto i = 0u; i < regular; i++)
			{
				builder.order[i] = static_cast<std::uint16_t>(i);
			}
			builder.build(0, regular);

			// one array, children pointing into it, as IW's files have it (the dumper writes them
			// as offsets into the array); each leaf's node list its own array
			auto* tree = mem->allocate<pathnode_tree_t>(elements.size());
			for (std::size_t i = 0; i < elements.size(); i++)
			{
				tree[i].axis = elements[i].axis;
				tree[i].dist = elements[i].dist;
				if (elements[i].axis < 0)
				{
					const auto [lo, hi] = builder.leaves[i];
					tree[i].u.s.nodeCount = static_cast<int>(hi - lo);
					tree[i].u.s.nodes = hi > lo ? mem->allocate<unsigned short>(hi - lo) : nullptr;
					for (auto k = lo; k < hi; k++)
					{
						tree[i].u.s.nodes[k - lo] = builder.order[k];
					}
				}
				else
				{
					tree[i].u.child[0] = &tree[reinterpret_cast<std::size_t>(elements[i].u.child[0])];
					tree[i].u.child[1] = &tree[reinterpret_cast<std::size_t>(elements[i].u.child[1])];
				}
			}
			asset->nodeTree = tree;
			asset->nodeTreeCount = static_cast<int>(elements.size());
		}

		json vec_json(const vec3& v)
		{
			return json::array({std::round(v[0] * 10.0) / 10.0, std::round(v[1] * 10.0) / 10.0, std::round(v[2] * 10.0) / 10.0});
		}
	}

	bool read_botwarfare(const std::string& path, std::vector<waypoint>* out, std::string* error)
	{
		std::string text;
		if (!utils::io::read_file(path, &text))
		{
			*error = "cannot read " + path;
			return false;
		}

		std::map<int, waypoint> found;
		std::map<int, bool> typed;
		std::size_t at = 0;
		while (at < text.size())
		{
			auto end = text.find('\n', at);
			if (end == std::string::npos)
			{
				end = text.size();
			}
			auto line = std::string_view(text).substr(at, end - at);
			at = end + 1;

			// "/* 28:04 */waypoints[3].children[1] = 4;"
			const auto key = line.find("waypoints[");
			if (key == std::string_view::npos)
			{
				continue;
			}
			line.remove_prefix(key + 10);
			const auto close = line.find(']');
			if (close == std::string_view::npos)
			{
				continue;
			}
			const auto index = std::atoi(std::string(line.substr(0, close)).data());
			if (index < 0 || index > 0xFFFF)
			{
				continue;
			}
			line.remove_prefix(close + 1);
			const auto equals = line.find('=');
			if (equals == std::string_view::npos)
			{
				continue;
			}
			const auto field = trim(line.substr(0, equals));
			const auto value = trim(line.substr(equals + 1));
			auto& wp = found[index];

			if (field.empty() || field == ".")
			{
				continue; // waypoints[i] = spawnstruct();
			}
			if (field == ".origin")
			{
				if (const auto v = parse_vector(value))
				{
					wp.origin = *v;
				}
			}
			else if (field == ".angles")
			{
				wp.angles = parse_vector(value);
			}
			else if (field == ".type")
			{
				const auto q0 = value.find('"');
				const auto q1 = value.find('"', q0 + 1);
				if (q0 != std::string_view::npos && q1 != std::string_view::npos)
				{
					wp.type = std::string(value.substr(q0 + 1, q1 - q0 - 1));
					typed[index] = true;
				}
			}
			else if (field.starts_with(".children["))
			{
				wp.children.push_back(std::atoi(std::string(value).data()));
			}
			// .childCount (MW2 format), .jav_point: not used
		}

		if (found.empty())
		{
			*error = path + " has no waypoints[i] assignments";
			return false;
		}
		// children are indices: a hole in the numbering would shift every link after it
		const auto count = static_cast<std::size_t>(found.rbegin()->first) + 1;
		if (count != found.size())
		{
			*error = utils::string::va("%s: waypoints numbered up to %zu but only %zu defined", path.data(), count - 1, found.size());
			return false;
		}
		out->clear();
		out->reserve(count);
		for (auto& [index, wp] : found)
		{
			if (!typed[index])
			{
				wp.type = "crouch";
			}
			out->push_back(std::move(wp));
		}
		return true;
	}

	bool read_entity_targets(const std::string& path, targets* out)
	{
		std::string text;
		if (!utils::io::read_file(path, &text))
		{
			return false;
		}

		// the objective entities of the stock game modes (Domination, Search and Destroy,
		// Demolition, Sabotage, Capture the Flag, Headquarters radios)
		static const std::set<std::string> objectives =
		{
			"flag_primary", "bombzone", "dd_bombzone", "sd_bomb_pickup_trig", "sab_bomb_pickup_trig", "sab_bomb_axis",
			"sab_bomb_allies", "ctf_zone_allies", "ctf_zone_axis", "hq_hardpoint",
		};

		for (const auto& ent : parse_entities(text))
		{
			const auto targetname = ent.find("targetname");
			const auto origin = ent.find("origin");
			if (targetname == ent.end() || origin == ent.end() || !objectives.contains(targetname->second))
			{
				continue;
			}
			const auto o = parse_origin(origin->second);
			if (!o)
			{
				continue;
			}
			const auto label = ent.find("script_label");
			out->objectives.push_back({targetname->second + (label != ent.end() ? "_" + label->second : ""), *o});

			const auto classname = ent.find("classname");
			const auto radius = ent.find("radius");
			if (targetname->second == "flag_primary" && classname != ent.end() && classname->second == "trigger_radius" &&
				radius != ent.end())
			{
				out->flags.push_back({label != ent.end() ? label->second : "?", *o, std::atof(radius->second.data())});
			}
		}
		return true;
	}

	bool build(const std::string& map, const std::vector<waypoint>& waypoints, const cm_trace::world& w,
		const targets& goals, zone_memory* mem, result* out, std::string* error)
	{
		graph g{};
		json report = json::object();
		report["map"] = map;

		// 1. waypoints, snapped to the floor under them (a floor far from the waypoint is another
		// floor - a brush entity's, which is not traced - so the waypoint keeps its height)
		unsigned int snapped = 0, unsnapped = 0;
		std::vector<std::uint32_t> node_of(waypoints.size());
		for (std::size_t i = 0; i < waypoints.size(); i++)
		{
			const auto& wp = waypoints[i];
			auto pos = wp.origin;
			std::optional<double> floor;
			for (const auto up : {kSnapUp, 16.0, 4.0})
			{
				const auto hit = w.first_hit(lifted(wp.origin, up), lifted(wp.origin, -kSnapDown), cm_trace::mask_floor);
				if (hit.hit && !hit.start_solid)
				{
					floor = hit.position[2];
					break;
				}
			}
			const auto on_floor = floor && std::abs(*floor - wp.origin[2]) <= kSnapTolerance;
			if (on_floor)
			{
				pos[2] = *floor;
				snapped++;
			}
			else
			{
				unsnapped++;
			}
			node_of[i] = g.add_node(pos, origin_kind::waypoint);
			g.nodes[node_of[i]].waypoint = static_cast<int>(i);
			g.nodes[node_of[i]].floor_unknown = !on_floor;
			if (wp.angles)
			{
				auto yaw = std::fmod((*wp.angles)[1], 360.0);
				g.nodes[node_of[i]].yaw = yaw < 0.0 ? yaw + 360.0 : yaw;
			}
		}

		// 2. Bot Warfare's links, once per pair
		std::set<std::pair<std::uint32_t, std::uint32_t>> pairs;
		unsigned int bad_children = 0;
		for (std::size_t i = 0; i < waypoints.size(); i++)
		{
			for (const auto child : waypoints[i].children)
			{
				if (child < 0 || static_cast<std::size_t>(child) >= waypoints.size() || static_cast<std::size_t>(child) == i)
				{
					bad_children++;
					continue;
				}
				const auto a = std::min<std::uint32_t>(static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(child));
				const auto b = std::max<std::uint32_t>(static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(child));
				pairs.emplace(a, b);
			}
		}

		// 3. walk every link; what does not walk becomes a traversal or goes
		std::vector<link_report> links;
		std::map<std::string, unsigned int> classes;
		for (const auto& [a, b] : pairs)
		{
			links.push_back(classify(g, w, waypoints, node_of[a], node_of[b]));
			classes[links.back().result.starts_with("dropped") ? "dropped" : links.back().result]++;
		}

		// 4. islands: link them to the main part where a walk both ways exists, else drop them
		unsigned int reconnected = 0, island_nodes_dropped = 0;
		{
			int count = 0;
			auto component = weak_components(g, &count);
			std::vector<std::size_t> sizes(count, 0);
			for (std::size_t i = 0; i < g.nodes.size(); i++)
			{
				if (component[i] >= 0)
				{
					sizes[component[i]]++;
				}
			}
			const auto main_id = count ? static_cast<int>(std::max_element(sizes.begin(), sizes.end()) - sizes.begin()) : -1;
			for (int island = 0; island < count; island++)
			{
				if (island == main_id)
				{
					continue;
				}
				std::vector<std::tuple<double, std::uint32_t, std::uint32_t>> tries;
				for (std::uint32_t i = 0; i < g.nodes.size(); i++)
				{
					if (component[i] != island || g.nodes[i].type != NODE_PATHNODE)
					{
						continue;
					}
					for (std::uint32_t j = 0; j < g.nodes.size(); j++)
					{
						if (component[j] == main_id && g.nodes[j].type == NODE_PATHNODE)
						{
							const auto d = dist3(g.nodes[i].pos, g.nodes[j].pos);
							if (d <= kReconnectRadius)
							{
								tries.emplace_back(d, i, j);
							}
						}
					}
				}
				std::sort(tries.begin(), tries.end());
				for (std::size_t k = 0; k < tries.size() && k < kReconnectTries; k++)
				{
					const auto [d, i, j] = tries[k];
					std::vector<vec3> profile;
					if (walks_both_ways(w, g.nodes[i].pos, g.nodes[j].pos, &profile))
					{
						g.add_edge(i, j, std::move(profile));
						reconnected++;
						break;
					}
				}
			}

			component = weak_components(g, &count);
			sizes.assign(count, 0);
			for (std::size_t i = 0; i < g.nodes.size(); i++)
			{
				if (component[i] >= 0)
				{
					sizes[component[i]]++;
				}
			}
			const auto keep = count ? static_cast<int>(std::max_element(sizes.begin(), sizes.end()) - sizes.begin()) : -1;
			for (std::size_t i = 0; i < g.nodes.size(); i++)
			{
				if (!g.nodes[i].removed && component[i] != keep)
				{
					g.nodes[i].removed = true;
					island_nodes_dropped++;
				}
			}
		}

		// 5. no plain link longer than kDensify
		const auto densified = densify(g);

		// 6. anchors where Bot Warfare skips a spawn room or an objective, then Domination flags
		// with fewer than 2 nodes inside
		unsigned int anchors_spawn = 0, anchors_objective = 0, anchors_flag = 0, anchors_failed = 0, targets_off_map = 0;
		json unanchored = json::array();
		auto main_set = [&]()
		{
			int count = 0;
			const auto component = weak_components(g, &count);
			std::vector<std::size_t> sizes(count, 0);
			for (std::size_t i = 0; i < g.nodes.size(); i++)
			{
				if (component[i] >= 0)
				{
					sizes[component[i]]++;
				}
			}
			std::vector<std::uint8_t> in(g.nodes.size(), 0);
			if (!count)
			{
				return in;
			}
			const auto best = static_cast<int>(std::max_element(sizes.begin(), sizes.end()) - sizes.begin());
			for (std::size_t i = 0; i < g.nodes.size(); i++)
			{
				in[i] = component[i] == best ? 1 : 0;
			}
			return in;
		};
		auto anchor_targets = [&](const std::vector<point>& list, unsigned int* made_count)
		{
			for (const auto& target : list)
			{
				const auto floor = snap_target(w, target.origin);
				if (!floor)
				{
					targets_off_map++;
					continue;
				}
				auto main = main_set();
				auto covered = false;
				for (const auto& [d, i] : nearest_nodes(g, *floor, kAnchorDistance, &main))
				{
					if (node_sees(w, *floor, g.nodes[i].pos))
					{
						covered = true;
						break;
					}
				}
				if (covered)
				{
					continue;
				}
				std::uint32_t node{};
				if (anchor_at(g, w, *floor, main, &node))
				{
					(*made_count)++;
					densify(g);
				}
				else
				{
					anchors_failed++;
					unanchored.push_back({{"name", target.name}, {"origin", vec_json(target.origin)}});
				}
			}
		};
		anchor_targets(goals.spawns, &anchors_spawn);
		anchor_targets(goals.objectives, &anchors_objective);

		json flags = json::array();
		for (const auto& flag : goals.flags)
		{
			auto inside = [&]()
			{
				std::size_t count = 0;
				for (const auto& n : g.nodes)
				{
					if (!n.removed && dist3(n.pos, flag.origin) <= flag.radius && std::abs(n.pos[2] - flag.origin[2]) <= kFlagHeight)
					{
						count++;
					}
				}
				return count;
			};
			const auto before = inside();
			if (before < kFlagMinNodes)
			{
				// the flag's own spot, then spots halfway to the trigger's edge
				std::vector<vec3> spots{flag.origin};
				for (auto k = 0; k < 8; k++)
				{
					const auto angle = k * std::numbers::pi / 4.0;
					spots.push_back({flag.origin[0] + std::cos(angle) * flag.radius * 0.5, flag.origin[1] + std::sin(angle) * flag.radius * 0.5, flag.origin[2]});
				}
				for (const auto& spot : spots)
				{
					if (inside() >= kFlagMinNodes)
					{
						break;
					}
					const auto floor = snap_target(w, spot);
					if (!floor || std::abs((*floor)[2] - flag.origin[2]) > kFlagHeight)
					{
						continue;
					}
					std::uint32_t node{};
					if (anchor_at(g, w, *floor, main_set(), &node))
					{
						anchors_flag++;
						densify(g);
					}
				}
			}
			flags.push_back({{"label", flag.label}, {"origin", vec_json(flag.origin)}, {"radius", flag.radius},
				{"nodes_before", before}, {"nodes", inside()}});
		}

		// 7. a ladder whose top has no other way down gets a jump down where the fall is safe,
		// else it goes (its top is then out of reach rather than a trap); then any traversal that
		// leaves the strongly connected main part for good goes, and whatever cannot reach the
		// main part is dropped
		unsigned int ladder_drops = 0, ladders_removed = 0, traps_removed = 0, unreachable_dropped = 0;
		for (auto& l : g.ladders)
		{
			const auto adj = g.adjacency();
			if (reachable_from(adj, {l.high_node})[l.low_node])
			{
				continue;
			}
			const auto lip = l.high_side.back();
			const auto landing = l.low_side[sample_back(l.low_side, kBackOff)];
			if (l.rise <= kSafeDrop && drop_clear(w, lip, landing))
			{
				const auto begin = g.add_node(lip, origin_kind::traversal);
				const auto end = g.add_node(landing, origin_kind::traversal);
				g.add_edge(l.high_node, begin, {});
				g.add_edge(end, l.low_node, {});
				g.add_traversal(begin, end, "jump_down_80", l.high_waypoint, l.low_waypoint);
				ladder_drops++;
			}
			else
			{
				g.negs[l.neg].removed = true;
				ladders_removed++;
			}
		}
		for (;;)
		{
			const auto main = largest_scc(g);
			auto removed = false;
			for (auto& n : g.negs)
			{
				if (!n.removed && main[n.begin] && !main[n.end] && !g.nodes[n.end].removed)
				{
					n.removed = true;
					traps_removed++;
					removed = true;
				}
			}
			if (removed)
			{
				continue;
			}
			// keep what can reach the main part (a one-way way in, e.g. a drop out of a spawn
			// room), drop the rest
			const auto adj = g.adjacency();
			const auto radj = reversed(adj);
			std::vector<std::uint32_t> members;
			for (std::uint32_t i = 0; i < g.nodes.size(); i++)
			{
				if (main[i])
				{
					members.push_back(i);
				}
			}
			const auto reaches = reachable_from(radj, members);
			for (std::size_t i = 0; i < g.nodes.size(); i++)
			{
				if (!g.nodes[i].removed && !reaches[i])
				{
					g.nodes[i].removed = true;
					unreachable_dropped++;
				}
			}
			break;
		}

		// 8. the final node list: live nodes with a link, in creation order
		const auto adj = g.adjacency();
		std::vector<std::uint8_t> linked(g.nodes.size(), 0);
		for (std::uint32_t i = 0; i < g.nodes.size(); i++)
		{
			for (const auto j : adj[i])
			{
				linked[i] = 1;
				linked[j] = 1;
			}
		}
		std::vector<int> index_of(g.nodes.size(), -1);
		std::vector<std::uint32_t> final_nodes;
		for (std::uint32_t i = 0; i < g.nodes.size(); i++)
		{
			if (!g.nodes[i].removed && linked[i])
			{
				index_of[i] = static_cast<int>(final_nodes.size());
				final_nodes.push_back(i);
			}
		}
		const auto r = static_cast<unsigned int>(final_nodes.size());
		if (r < 2)
		{
			*error = utils::string::va("only %u nodes left after the walk checks", r);
			return false;
		}
		if (r > 0x1000)
		{
			// the bots' per-node bitset at 0x144DB8860 holds 4096 nodes
			*error = utils::string::va("%u nodes; the bots' node bitset holds 4096", r);
			return false;
		}

		// links per node: plain edges both ways, a traversal BEGIN -> END
		std::vector<std::map<std::uint32_t, bool>> links_of(r);   // target -> negotiation link
		for (const auto& e : g.edges)
		{
			if (e.removed || index_of[e.a] < 0 || index_of[e.b] < 0)
			{
				continue;
			}
			const auto a = static_cast<std::uint32_t>(index_of[e.a]);
			const auto b = static_cast<std::uint32_t>(index_of[e.b]);
			links_of[a].try_emplace(b, false);
			links_of[b].try_emplace(a, false);
		}
		std::map<std::string, unsigned int> traversals;
		std::vector<std::uint8_t> negotiates(r, 0);
		for (const auto& n : g.negs)
		{
			if (n.removed || index_of[n.begin] < 0 || index_of[n.end] < 0)
			{
				continue;
			}
			links_of[index_of[n.begin]][static_cast<std::uint32_t>(index_of[n.end])] = true;
			traversals[n.animscript]++;
			negotiates[index_of[n.begin]] = 1;
			negotiates[index_of[n.end]] = 1;
		}
		// 2026-10-08 (S3 review): a traversal the ladder or trap pass removed, or whose other end
		// was dropped, left its nodes typed BEGIN / END without a negotiation link - which no
		// stock map has (every BEGIN carries exactly one, to its END), so the engine's traversal
		// code never met one. They stay as plain path nodes.
		unsigned int demoted = 0;
		for (std::uint32_t k = 0; k < r; k++)
		{
			auto& n = g.nodes[final_nodes[k]];
			if ((n.type == NODE_NEGOTIATION_BEGIN || n.type == NODE_NEGOTIATION_END) && !negotiates[k])
			{
				n.type = NODE_PATHNODE;
				n.targetname.clear();
				n.target.clear();
				n.animscript.clear();
				demoted++;
			}
		}

		// 9. PathData
		auto* asset = mem->allocate<PathData>();
		asset->name = mem->duplicate_string("maps/mp/" + map + ".d3dbsp");
		asset->nodeCount = r;
		asset->nodes = mem->allocate<pathnode_t>(r);
		asset->parentIndexResolved = false;
		asset->version = 21;
		out->strings.assign(r, {});

		std::array<unsigned int, 3> stance{};
		json low_headroom = json::array();
		std::uint64_t link_total = 0;
		for (std::uint32_t k = 0; k < r; k++)
		{
			const auto& src = g.nodes[final_nodes[k]];
			auto& c = asset->nodes[k].constant;
			c.type = src.type;
			c.vLocalOrigin[0] = static_cast<float>(src.pos[0]);
			c.vLocalOrigin[1] = static_cast<float>(src.pos[1]);
			c.vLocalOrigin[2] = static_cast<float>(src.pos[2]);

			auto yaw = src.yaw;
			if (!yaw)
			{
				// the direction of its first link, as no Bot Warfare angle says otherwise
				for (const auto& [target, negotiation] : links_of[k])
				{
					yaw = yaw_of(src.pos, g.nodes[final_nodes[target]].pos);
					break;
				}
			}
			const auto angle = static_cast<float>(yaw.value_or(0.0));
			c.___u9.yaw_orient.fLocalAngle = angle;
			c.___u9.yaw_orient.localForward[0] = static_cast<float>(std::cos(yaw.value_or(0.0) * std::numbers::pi / 180.0));
			c.___u9.yaw_orient.localForward[1] = static_cast<float>(std::sin(yaw.value_or(0.0) * std::numbers::pi / 180.0));

			// stance from headroom, so no bot is sent to stand where a 70-unit player cannot
			// (IW's own no-stand flags are not headroom - -pathselftest - but these nodes have no
			// level designer behind them); at least prone stays allowed (no stance at all is the
			// compile error PNERR_NOSTANCE)
			auto flags_value = (src.type == NODE_NEGOTIATION_BEGIN || src.type == NODE_NEGOTIATION_END) ? kTraversalFlags : 0u;
			const auto headroom = w.clearance(src.pos, kStandHeight + 2.0);
			if (headroom < kStandHeight)
			{
				low_headroom.push_back({{"node", k}, {"headroom", std::round(headroom)}, {"origin", vec_json(src.pos)},
					{"waypoint", src.waypoint}, {"type", src.type}});
				flags_value |= kNoStand;
				stance[headroom < kCrouchHeight ? 2 : 1]++;
				if (headroom < kCrouchHeight)
				{
					flags_value |= kNoCrouch;
				}
			}
			else
			{
				stance[0]++;
			}
			c.spawnflags = flags_value;

			c.wOverlapNode[0] = -1;
			c.wOverlapNode[1] = -1;
			std::vector<std::pair<double, std::uint32_t>> close;
			for (const auto& [target, negotiation] : links_of[k])
			{
				const auto d = dist3(src.pos, g.nodes[final_nodes[target]].pos);
				if (d <= kOverlapRadius)
				{
					close.emplace_back(d, target);
				}
			}
			std::sort(close.begin(), close.end());
			for (std::size_t o = 0; o < close.size() && o < 2; o++)
			{
				c.wOverlapNode[o] = static_cast<short>(close[o].second);
			}

			const auto count = static_cast<unsigned int>(links_of[k].size());
			c.totalLinkCount = static_cast<unsigned short>(count);
			c.Links = count ? mem->allocate<pathlink_s>(count) : nullptr;   // one array per node: the dumper dedupes by address
			auto l = 0u;
			for (const auto& [target, negotiation] : links_of[k])   // std::map: sorted by nodeNum
			{
				c.Links[l].fDist = static_cast<float>(dist2(src.pos, g.nodes[final_nodes[target]].pos));
				c.Links[l].nodeNum = static_cast<unsigned short>(target);
				c.Links[l].negotiationLink = negotiation ? 1 : 0;
				l++;
			}
			link_total += count;

			out->strings[k] = {src.targetname, src.target, src.animscript};
		}

		// 10. pathVis: eye to eye, the world's collision
		const auto vis_bits = static_cast<std::uint64_t>(r) * (r - 1) / 2;
		const auto vis_bytes = (vis_bits + 7) / 8;
		std::vector<std::uint8_t> visible(vis_bits, 0);
		parallel_for(r, [&](const std::size_t i)
		{
			const vec3 eye_i{asset->nodes[i].constant.vLocalOrigin[0], asset->nodes[i].constant.vLocalOrigin[1],
				asset->nodes[i].constant.vLocalOrigin[2] + kEyeHeight};
			const auto row = i ? static_cast<std::uint64_t>(i) * (i - 1) / 2 : 0;
			for (std::size_t j = 0; j < i; j++)
			{
				const vec3 eye_j{asset->nodes[j].constant.vLocalOrigin[0], asset->nodes[j].constant.vLocalOrigin[1],
					asset->nodes[j].constant.vLocalOrigin[2] + kEyeHeight};
				visible[row + j] = w.sight(eye_i, eye_j) ? 1 : 0;
			}
		});
		auto* vis = mem->allocate<unsigned char>(vis_bytes);
		std::uint64_t visible_pairs = 0;
		for (std::uint64_t bit = 0; bit < vis_bits; bit++)
		{
			if (visible[bit])
			{
				vis[bit >> 3] |= static_cast<unsigned char>(1u << (bit & 7));
				visible_pairs++;
			}
		}
		asset->pathVis = vis;
		asset->visBytes = static_cast<int>(vis_bytes);

		std::uint64_t linked_pairs = 0, linked_visible = 0;
		for (std::uint32_t i = 0; i < r; i++)
		{
			for (const auto& [target, negotiation] : links_of[i])
			{
				const auto hi = std::max(i, target);
				const auto lo = std::min(i, target);
				linked_pairs++;
				linked_visible += visible[static_cast<std::uint64_t>(hi) * (hi - 1) / 2 + lo];
			}
		}

		// 11. kd-tree
		build_tree(asset, r, mem);

		// report
		unsigned int count_waypoint = 0, count_traversal = 0, count_densify = 0, count_anchor = 0;
		for (const auto i : final_nodes)
		{
			switch (g.nodes[i].kind)
			{
			case origin_kind::waypoint: count_waypoint++; break;
			case origin_kind::traversal: count_traversal++; break;
			case origin_kind::densify: count_densify++; break;
			case origin_kind::anchor: count_anchor++; break;
			}
		}
		json link_list = json::array();
		for (const auto& l : links)
		{
			if (l.result != "walk")
			{
				link_list.push_back({{"a", l.a}, {"b", l.b}, {"result", l.result}, {"detail", l.detail},
					{"rise", std::round(l.rise)}, {"gap", std::round(l.gap)}, {"stop_a", vec_json(l.stop_a)}, {"stop_b", vec_json(l.stop_b)}});
			}
		}
		// Bot Warfare's camp spots (a crouch waypoint with exactly one child, _bot_utility.gsc:1418)
		// stay path nodes facing Bot Warfare's way
		unsigned int camp = 0, camp_kept = 0;
		for (std::size_t i = 0; i < waypoints.size(); i++)
		{
			if (waypoints[i].type == "crouch" && waypoints[i].children.size() == 1 && waypoints[i].angles)
			{
				camp++;
				camp_kept += index_of[node_of[i]] >= 0 ? 1 : 0;
			}
		}
		report["waypoints"] = {{"count", waypoints.size()}, {"snapped", snapped}, {"kept_height", unsnapped}, {"bad_children", bad_children},
			{"camp_spots", camp}, {"camp_spots_kept", camp_kept}};
		report["bw_links"] = {{"pairs", pairs.size()}, {"classes", classes}, {"not_walked", link_list}};
		report["traversals"] = traversals;
		report["ladders"] = {{"count", g.ladders.size()}, {"jump_down_added", ladder_drops}, {"removed_dead_end", ladders_removed}};
		report["islands"] = {{"reconnected", reconnected}, {"nodes_dropped", island_nodes_dropped}};
		report["densified_nodes"] = densified;
		report["anchors"] = {{"spawn", anchors_spawn}, {"objective", anchors_objective}, {"flag", anchors_flag}, {"failed", anchors_failed},
			{"targets_without_floor", targets_off_map}, {"unanchored", unanchored}};
		report["flags"] = flags;
		report["traps_removed"] = traps_removed;
		report["traversal_nodes_demoted"] = demoted;
		report["unreachable_dropped"] = unreachable_dropped;
		report["nodes"] = {{"regular", r}, {"from_waypoints", count_waypoint}, {"traversal", count_traversal}, {"densify", count_densify},
			{"anchor", count_anchor}, {"stand", stance[0]}, {"crouch_only", stance[1]}, {"prone_only", stance[2]}, {"low_headroom", low_headroom}};
		report["links"] = {{"total", link_total}, {"linked_visible", linked_visible}, {"linked_pairs", linked_pairs}};
		report["vis"] = {{"visible_pairs", visible_pairs}, {"pairs", vis_bits}, {"eye", kEyeHeight}};
		report["tree"] = {{"elements", asset->nodeTreeCount}};

		out->asset = asset;
		out->report = std::move(report);
		return true;
	}

	std::uint64_t order_hash(const PathData* asset, const unsigned int regular)
	{
		std::uint64_t hash = 0xcbf29ce484222325ull;
		auto feed = [&](const void* data, const std::size_t size)
		{
			const auto* bytes = static_cast<const std::uint8_t*>(data);
			for (std::size_t i = 0; i < size; i++)
			{
				hash ^= bytes[i];
				hash *= 0x100000001b3ull;
			}
		};
		for (auto i = 0u; i < regular && i < asset->nodeCount; i++)
		{
			const std::uint16_t type = asset->nodes[i].constant.type;
			feed(&type, sizeof(type));
			feed(asset->nodes[i].constant.vLocalOrigin, sizeof(float[3]));
		}
		return hash;
	}

	std::string entity_fragment(const std::string& map, const PathData* asset, const unsigned int regular,
		const std::vector<node_strings>& strings)
	{
		// the classnames of the types this compiler makes (others for completeness)
		static const std::unordered_map<std::uint16_t, const char*> classnames =
		{
			{NODE_PATHNODE, "node_pathnode"}, {NODE_COVER_STAND, "node_cover_stand"}, {NODE_COVER_CROUCH, "node_cover_crouch"},
			{NODE_COVER_RIGHT, "node_cover_right"}, {NODE_COVER_LEFT, "node_cover_left"},
			{NODE_NEGOTIATION_BEGIN, "node_negotiation_begin"}, {NODE_NEGOTIATION_END, "node_negotiation_end"},
		};

		const auto hash = order_hash(asset, regular);
		std::string out = utils::string::va("// %s: %u node entities for x64-zt -compilepaths' PathData, order hash %016llx (fix-mapents.py splices these in)\n",
			map.data(), regular, hash);
		for (auto i = 0u; i < regular; i++)
		{
			const auto& c = asset->nodes[i].constant;
			const auto found = classnames.find(c.type);
			out += "{\n";
			out += utils::string::va("\"classname\" \"%s\"\n", found != classnames.end() ? found->second : "node_pathnode");
			out += utils::string::va("\"origin\" \"%g %g %g\"\n", c.vLocalOrigin[0], c.vLocalOrigin[1], c.vLocalOrigin[2]);
			out += utils::string::va("\"angles\" \"0 %g 0\"\n", c.___u9.yaw_orient.fLocalAngle);
			if (c.spawnflags)
			{
				out += utils::string::va("\"spawnflags\" \"%u\"\n", c.spawnflags);
			}
			if (i < strings.size())
			{
				if (!strings[i].targetname.empty()) out += "\"targetname\" \"" + strings[i].targetname + "\"\n";
				if (!strings[i].target.empty()) out += "\"target\" \"" + strings[i].target + "\"\n";
				if (!strings[i].animscript.empty()) out += "\"animscript\" \"" + strings[i].animscript + "\"\n";
			}
			if (i == 0)
			{
				// the stamp validate-map.py compares with the built _path zone; script_linkname is
				// one of the keys SP_PathNode never applies to a node (field table 0x1409E5F50)
				out += utils::string::va("\"script_linkname\" \"mw3paths %u %016llx\"\n", regular, hash);
			}
			out += "}\n";
		}
		return out;
	}

	json coverage(const PathData* asset, const unsigned int regular, const cm_trace::world* w, const targets& goals)
	{
		json out = json::object();
		out["radius"] = kCoverRadius;
		out["trace"] = w ? utils::string::va("0x%X from %g up", kNearestNodeMask, kCoverEye) : "none (no collision map)";

		auto check = [&](const std::vector<point>& list)
		{
			json items = json::array();
			for (const auto& target : list)
			{
				std::optional<vec3> floor = target.origin;
				if (w)
				{
					floor = snap_target(*w, target.origin);
				}
				json item = {{"name", target.name}, {"origin", vec_json(target.origin)}};
				if (!floor)
				{
					item["status"] = "no floor";
					items.push_back(item);
					continue;
				}
				std::vector<std::pair<double, std::uint32_t>> nearby;
				for (auto i = 0u; i < regular; i++)
				{
					const auto& o = asset->nodes[i].constant.vLocalOrigin;
					const auto d = dist3(*floor, {o[0], o[1], o[2]});
					if (d <= kCoverRadius)
					{
						nearby.emplace_back(d, i);
					}
				}
				std::sort(nearby.begin(), nearby.end());
				std::optional<std::pair<double, std::uint32_t>> seen;
				for (const auto& candidate : nearby)
				{
					const auto& o = asset->nodes[candidate.second].constant.vLocalOrigin;
					if (!w || node_sees(*w, *floor, {o[0], o[1], o[2]}))
					{
						seen = candidate;
						break;
					}
				}
				item["floor"] = std::round((*floor)[2] * 10.0) / 10.0;
				item["nearest"] = nearby.empty() ? json() : json(std::round(nearby.front().first));
				if (seen)
				{
					item["status"] = "ok";
					item["node"] = seen->second;
					item["distance"] = std::round(seen->first);
				}
				else
				{
					item["status"] = nearby.empty() ? "no node within radius" : "no node in sight within radius";
				}
				items.push_back(item);
			}
			return items;
		};

		out["spawns"] = check(goals.spawns);
		out["objectives"] = check(goals.objectives);
		unsigned int failed = 0, skipped = 0;
		for (const auto* list : {&out["spawns"], &out["objectives"]})
		{
			for (const auto& item : *list)
			{
				const auto status = item["status"].get<std::string>();
				failed += status != "ok" && status != "no floor" ? 1 : 0;
				skipped += status == "no floor" ? 1 : 0;
			}
		}
		out["failed"] = failed;
		out["no_floor"] = skipped;
		return out;
	}
}
