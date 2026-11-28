#include <std_include.hpp>

#include "../include.hpp"
#include "gfximage.hpp"
#include "gfxworld.hpp"
#include "material.hpp"
#include "xmodel.hpp"

namespace zonetool::iw8::converter::iw9
{
	namespace
	{
		namespace target = zonetool::iw9;

		template <typename T>
		unsigned char* zeroed_bytes(const std::size_t count, utils::memory::allocator& allocator)
		{
			if (!count)
			{
				return nullptr;
			}

			return reinterpret_cast<unsigned char*>(allocator.allocate_array<T>(count));
		}

		template <typename T>
		unsigned char* copied_bytes(const T* source, const std::size_t count, utils::memory::allocator& allocator)
		{
			if (!source || !count)
			{
				return nullptr;
			}

			const auto result = allocator.allocate_array<T>(count);
			std::memcpy(result, source, sizeof(T) * count);
			return reinterpret_cast<unsigned char*>(result);
		}

		unsigned short cluster_count(const GfxSurface& surface)
		{
			return static_cast<unsigned short>((surface.tris.triCount + 63) / 64);
		}

		template <typename T>
		T read_at(const char* data, const std::size_t offset)
		{
			T value;
			std::memcpy(&value, data + offset, sizeof(T));
			return value;
		}

		template <typename T>
		void append(std::vector<char>& data, const T& value)
		{
			const auto bytes = reinterpret_cast<const char*>(&value);
			data.insert(data.end(), bytes, bytes + sizeof(T));
		}

		unsigned int append_stream(std::vector<char>& data, const GfxWorldDrawVerts& verts, const unsigned int offset, const std::size_t size)
		{
			if (!offset || !verts.auxData || offset + size > verts.auxDataSize)
			{
				return 0;
			}

			const auto result = static_cast<unsigned int>(data.size());
			data.insert(data.end(), verts.auxData + offset, verts.auxData + offset + size);
			return result;
		}

		unsigned int append_colors(std::vector<char>& data, const GfxWorldDrawVerts& verts, const GfxWorldSurfData& source, const unsigned int vertex_count)
		{
			if (source.layerCount > 1)
			{
				return append_stream(data, verts, source.colorOffset, 4ull * vertex_count);
			}

			if (!source.colorOffset || !verts.auxData || source.colorOffset + 4ull * vertex_count > verts.auxDataSize)
			{
				return 0;
			}

			const auto result = static_cast<unsigned int>(data.size());
			for (auto i = 0u; i < vertex_count; i++)
			{
				append(data, read_at<std::uint32_t>(verts.auxData, source.colorOffset + 4ull * i) >> 24); // TODO: s4_iw8 convert_vertex_color inverse
			}

			return result;
		}

		template <typename Round>
		std::uint64_t pack_position(const std::array<float, 3>& position, const gfxworld::zone_vertex_block& block, const Round& round)
		{
			std::uint64_t packed = 0;
			for (auto axis = 0; axis < 3; axis++)
			{
				const auto value = std::clamp(round((position[axis] - block.origin[axis]) / block.scale), 0.0f, 2097151.0f);
				packed |= static_cast<std::uint64_t>(value) << (21 * axis);
			}

			return packed;
		}

		void build_vertex_block(const GfxWorldDrawVerts& verts, const GfxWorldSurfData& source, gfxworld::zone_vertex_block& block, std::vector<char>& data)
		{
			const auto vertex_count = block.vertex_count;
			if (!verts.posData || source.xyzOffset + 12ull * vertex_count > verts.posDataSize)
			{
				return;
			}

			std::array<float, 3> mins{}, maxs{};
			for (auto i = 0u; i < vertex_count; i++)
			{
				const auto position = read_at<std::array<float, 3>>(verts.posData, source.xyzOffset + 12ull * i);
				for (auto axis = 0; axis < 3; axis++)
				{
					mins[axis] = i ? std::min(mins[axis], position[axis]) : position[axis];
					maxs[axis] = i ? std::max(maxs[axis], position[axis]) : position[axis];
				}
			}

			auto extent = 0.0f;
			for (auto axis = 0; axis < 3; axis++)
			{
				block.origin[axis] = std::floor(mins[axis]);
				extent = std::max(extent, maxs[axis] - block.origin[axis]);
			}

			block.scale = 1.0f / 128.0f;
			while (extent / block.scale > 2097151.0f)
			{
				block.scale *= 2.0f;
			}

			block.xyz_offset = static_cast<unsigned int>(data.size());
			for (auto i = 0u; i < vertex_count; i++)
			{
				const auto position = read_at<std::array<float, 3>>(verts.posData, source.xyzOffset + 12ull * i);
				append(data, pack_position(position, block, [](const float value) { return std::round(value); }));
			}

			block.tangent_frame_offset = append_stream(data, verts, source.tangentFrameOffset, 4ull * vertex_count);
			block.lmap_coord_offset = append_stream(data, verts, source.lmapCoordOffset, 8ull * vertex_count);
			block.color_offset = append_colors(data, verts, source, vertex_count);
			block.tex_coord_offset = append_stream(data, verts, source.texCoordOffset, 8ull * source.layerCount * vertex_count);
			for (auto layer = 0u; layer < std::size(block.normal_transform_offset); layer++)
			{
				block.normal_transform_offset[layer] = append_stream(data, verts, source.normalTransformOffset[layer], 4ull * vertex_count);
			}

			block.valid = true;
		}

		target::GfxWorldTriCluster build_tri_cluster(const GfxWorldDrawVerts& verts, const GfxSurface& surface, const GfxWorldSurfData& source,
			const gfxworld::zone_vertex_block& block, const unsigned int first_tri, const unsigned int tri_count)
		{
			target::GfxWorldTriCluster cluster{};
			cluster.cone = 0xE0080200; // TODO: stock value, no cone
			cluster.unknown14 = -std::numeric_limits<float>::max();
			cluster.unknown18 = -std::numeric_limits<float>::max();
			cluster.triOffset = static_cast<unsigned short>(first_tri);
			cluster.triCount = static_cast<unsigned short>(tri_count);

			const auto first_index = surface.tris.baseIndex + 3ull * first_tri;
			if (!block.valid || !verts.indices || first_index + 3ull * tri_count > verts.indexCount)
			{
				return cluster;
			}

			std::array<float, 3> mins{}, maxs{};
			for (auto i = 0u; i < 3 * tri_count; i++)
			{
				const auto index = std::min<unsigned int>(verts.indices[first_index + i], block.vertex_count - 1);
				const auto position = read_at<std::array<float, 3>>(verts.posData, source.xyzOffset + 12ull * index);
				for (auto axis = 0; axis < 3; axis++)
				{
					mins[axis] = i ? std::min(mins[axis], position[axis]) : position[axis];
					maxs[axis] = i ? std::max(maxs[axis], position[axis]) : position[axis];
				}
			}

			cluster.mins = pack_position(mins, block, [](const float value) { return std::floor(value); });
			cluster.maxs = pack_position(maxs, block, [](const float value) { return std::ceil(value); });
			return cluster;
		}

		gfxworld::zone_geometry build_zone_geometry(const GfxWorld* world, const unsigned int zone_index, const GfxWorldDrawVerts& verts)
		{
			const auto& surfaces = world->surfaces;

			gfxworld::zone_geometry geometry;
			geometry.data.resize(4);
			geometry.blocks.resize(surfaces.surfDataCount);

			for (auto i = 0u; i < surfaces.count; i++)
			{
				const auto& surface = surfaces.surfaces[i];
				if (surface.transientZone == zone_index && surface.surfDataIndex < surfaces.surfDataCount)
				{
					auto& block = geometry.blocks[surface.surfDataIndex];
					block.vertex_count = std::max<unsigned int>(block.vertex_count, surface.tris.vertexCount);
				}
			}

			for (auto i = 0u; i < surfaces.surfDataCount; i++)
			{
				if (geometry.blocks[i].vertex_count && surfaces.surfData[i].transientZone == zone_index)
				{
					build_vertex_block(verts, surfaces.surfData[i], geometry.blocks[i], geometry.data);
				}
			}

			for (auto i = 0u; i < surfaces.count; i++)
			{
				const auto& surface = surfaces.surfaces[i];
				if (surface.transientZone != zone_index)
				{
					continue;
				}

				const auto valid = surface.surfDataIndex < surfaces.surfDataCount;
				const auto& block = valid ? geometry.blocks[surface.surfDataIndex] : gfxworld::zone_vertex_block{};
				const auto& source = surfaces.surfData[valid ? surface.surfDataIndex : 0];
				for (auto tri = 0u; tri < surface.tris.triCount; tri += 64)
				{
					geometry.clusters.emplace_back(build_tri_cluster(verts, surface, source, block, tri, std::min<unsigned int>(64, surface.tris.triCount - tri)));
				}
			}

			return geometry;
		}

		target::XHash image_name(const char* name)
		{
			return std::string_view(name).find('*') != std::string_view::npos ? target::xhash(name) : target::xhash_named(name);
		}

		target::GfxImage* image_reference(GfxImage* image, utils::memory::allocator& allocator)
		{
			if (!image)
			{
				return nullptr;
			}

			gfximage::dump(image);
			const auto result = allocator.allocate<target::GfxImage>();
			result->name = image_name(image->name);
			return result;
		}

		void convert_bounds(const Bounds& bounds, target::GfxWorld* result)
		{
			for (auto i = 0; i < 3; i++)
			{
				result->mins[i] = bounds.midPoint[i] - bounds.halfSize[i];
				result->maxs[i] = bounds.midPoint[i] + bounds.halfSize[i];
				result->unknown3C[i] = result->mins[i];
				result->unknown48[i] = result->maxs[i];
			}
		}

		void convert_surfaces(const GfxWorld* asset, target::GfxWorld* result, utils::memory::allocator& allocator)
		{
			const auto& source = asset->surfaces;
			auto& surfaces = result->surfaces;
			const auto count = source.count;

			std::vector<Material*> materials;
			std::unordered_map<const Material*, unsigned int> material_indices;
			for (auto i = 0u; i < count; i++)
			{
				const auto material = source.surfaces[i].material;
				if (material_indices.emplace(material, static_cast<unsigned int>(materials.size())).second)
				{
					materials.emplace_back(material);
				}
			}

			surfaces.unknown0 = count;
			surfaces.unknown4 = asset->modelCount ? asset->models[0].startSurfIndex + asset->models[0].surfaceCount : count;
			surfaces.unknown8 = count;
			surfaces.unknownC = static_cast<unsigned int>(materials.size());

			const auto records = allocator.allocate_array<target::GfxWorldSurface>(count);
			const auto indices = allocator.allocate_array<unsigned int>(count);
			const auto bounds = allocator.allocate_array<Bounds>(count);
			const auto zones = allocator.allocate_array<unsigned short>(count);
			const auto quantization = allocator.allocate_array<vec4_t>(count);
			const auto draw_data = allocator.allocate_array<target::GfxWorldUgbSurfData>(count);

			std::unordered_map<unsigned int, gfxworld::zone_geometry> geometry;
			std::unordered_map<unsigned int, unsigned int> next_cluster;
			auto lost = 0u;
			for (auto i = 0u; i < count; i++)
			{
				const auto& surface = source.surfaces[i];
				auto& record = records[i];
				record.baseIndex = surface.tris.baseIndex;
				record.firstCluster = next_cluster[surface.transientZone];
				record.ugbIndex = i;
				record.materialIndex = material_indices[surface.material];
				record.triCount = surface.tris.triCount;
				record.clusterCount = cluster_count(surface);
				record.vertexCount = surface.tris.vertexCount;
				record.transientZone = surface.transientZone;
				record.unknown1C = 63;
				record.flags = surface.flags;
				record.unknown1E = 0xFFFF;
				next_cluster[surface.transientZone] += record.clusterCount;

				indices[i] = i;
				zones[i] = surface.transientZone;
				bounds[i] = source.surfaceBounds[i].bounds;

				auto& data = draw_data[i];
				data.transientZone = surface.transientZone;
				data.unknown14 = 0xFFFF;
				data.unknown18 = surface.lightmapIndex; // TODO: stock values 0 to 6 and 0x1FE

				const auto zone = surface.transientZone < std::size(asset->draw.transientZones) ? asset->draw.transientZones[surface.transientZone] : nullptr;
				if (!zone || surface.surfDataIndex >= source.surfDataCount)
				{
					lost++;
					continue;
				}

				auto entry = geometry.find(surface.transientZone);
				if (entry == geometry.end())
				{
					entry = geometry.emplace(surface.transientZone, build_zone_geometry(asset, surface.transientZone, zone->drawVerts)).first;
				}

				const auto& block = entry->second.blocks[surface.surfDataIndex];
				if (!block.valid)
				{
					lost++;
					continue;
				}

				record.xyzOffset = block.xyz_offset;
				std::memcpy(data.xyzOrigin, block.origin, sizeof(data.xyzOrigin));
				data.xyzScale = block.scale;
				data.layerCount = source.surfData[surface.surfDataIndex].layerCount;
				data.vertexCount = block.vertex_count;
				data.xyzOffset = block.xyz_offset;
				data.tangentFrameOffset = block.tangent_frame_offset;
				data.lmapCoordOffset = block.lmap_coord_offset;
				data.colorOffset = block.color_offset;
				data.texCoordOffset = block.tex_coord_offset;
				std::memcpy(data.normalTransformOffset, block.normal_transform_offset, sizeof(data.normalTransformOffset));
				std::memcpy(quantization[i], &data, sizeof(vec4_t));
			}

			if (lost)
			{
				ZONETOOL_WARNING("gfxworld \"%s\": %u of %u surfaces have no vertex data", asset->name, lost, count);
			}

			surfaces.unknown60 = reinterpret_cast<unsigned char*>(indices);
			surfaces.unknown68 = reinterpret_cast<unsigned char*>(records);
			surfaces.unknown78 = reinterpret_cast<unsigned char*>(bounds);
			surfaces.unknown88 = reinterpret_cast<unsigned char*>(zones);
			surfaces.unknownA0 = reinterpret_cast<unsigned char*>(draw_data);
			surfaces.unknownA8 = reinterpret_cast<unsigned char*>(quantization);
			surfaces.unknownB8 = zeroed_bytes<char>(0x80 * count, allocator);
			surfaces.unknownC0 = zeroed_bytes<char>(0xC * count, allocator);

			surfaces.unknown90 = allocator.allocate_array<target::Material*>(materials.size());
			const auto material_flags = allocator.allocate_array<unsigned int>(materials.size());
			for (auto i = 0u; i < materials.size(); i++)
			{
				surfaces.unknown90[i] = material::reference(materials[i], allocator);
				material_flags[i] = 0xFFFFFFFF;
			}

			surfaces.unknown98 = zeroed_bytes<unsigned int>(materials.size(), allocator);
			surfaces.unknown138 = reinterpret_cast<unsigned char*>(material_flags);

			surfaces.unknown10 = asset->modelCount;
			surfaces.unknown58 = allocator.allocate_array<target::GfxWorldSurfaceGroup>(asset->modelCount);
			for (auto i = 0; i < asset->modelCount; i++)
			{
				const auto& model = asset->models[i];
				auto& group = surfaces.unknown58[i];
				std::memcpy(group.bounds.midPoint, model.bounds.midPoint, sizeof(group.bounds.midPoint));
				std::memcpy(group.bounds.halfSize, model.bounds.halfSize, sizeof(group.bounds.halfSize));
				group.startSurfIndex = model.startSurfIndex;
				group.endSurfIndex = model.startSurfIndex + model.surfaceCount;
			}

			ZONETOOL_WARNING("gfxworld \"%s\": surface sort ranges and the surface buffers are not converted", asset->name);
		}

		void convert_static_model_expansion(const GfxStaticModelExpansion& source, target::GfxWorldStaticModelExpansion& result)
		{
			result.firstStaticModelSurfaceIndex = source.firstStaticModelSurfaceIndex;
			result.numLods = static_cast<unsigned char>(source.numLods << 4);
			result.numSurfs = source.numSurfs;
			std::memcpy(&result.modelBounds, &source.modelBounds, sizeof(result.modelBounds));
			std::memcpy(result.lodInfo, source.lodInfo, sizeof(result.lodInfo));

			result.lodDist[0] = 0.0f;
			for (auto i = 0u; i < source.numLods && i < std::size(source.lodDist); i++)
			{
				result.lodDist[i + 1] = source.lodDist[i];
			}
		}

		void convert_static_models(const GfxWorld* asset, target::GfxWorld* result, utils::memory::allocator& allocator)
		{
			const auto& source = asset->smodels;
			auto& smodels = result->smodels;

			smodels.unknown0 = source.surfaceCount;
			smodels.unknown4 = source.modelCount;
			smodels.unknown8 = source.collectionCount;
			smodels.unknownC = source.instanceCount;
			smodels.unknown10 = source.clutterCollectionCount;
			smodels.unknown18 = source.lmapTransformsCount;
			smodels.unknown1C = source.materialCount;

			smodels.unknown50 = copied_bytes(source.surfaces, source.surfaceCount, allocator);

			smodels.unknown58 = allocator.allocate_array<target::GfxWorldStaticModelInst>(source.modelCount);
			for (auto i = 0u; i < source.modelCount; i++)
			{
				smodels.unknown58[i].unknown0 = xmodel::reference(source.models[i].model, allocator);
				smodels.unknown58[i].unknown8[0] = static_cast<char>(source.models[i].flags);
			}

			smodels.unknown60 = copied_bytes(source.clutterCollections, source.clutterCollectionCount, allocator);
			smodels.unknown68 = copied_bytes(source.collections, source.collectionCount, allocator);
			smodels.unknown80 = copied_bytes(source.instanceFlags, source.instanceCount, allocator);
			smodels.unknown88 = copied_bytes(source.collectionBounds, source.collectionCount, allocator);

			smodels.unknown90 = allocator.allocate_array<target::Material*>(source.materialCount);
			for (auto i = 0u; i < source.materialCount; i++)
			{
				smodels.unknown90[i] = material::reference(source.materials[i], allocator);
			}

			smodels.unknown98 = copied_bytes(source.modelStaticIndirection, source.instanceCount, allocator);

			const auto instances = allocator.allocate_array<target::GfxWorldSModelInstanceData>(source.instanceCount);
			for (auto i = 0u; i < source.instanceCount; i++)
			{
				const auto& instance = source.smodelInstanceData[i];
				std::memcpy(instances[i].translation, instance.translation, sizeof(instances[i].translation));
				std::memcpy(instances[i].orientation, instance.orientation, sizeof(instances[i].orientation));
				instances[i].scale = half_float::float_to_half(instance.scale);
			}
			smodels.unknownA8 = reinterpret_cast<unsigned char*>(instances);

			smodels.unknownB8 = copied_bytes(source.lmapTransforms, source.lmapTransformsCount, allocator);
			smodels.unknownC8 = copied_bytes(source.smodelSurfData, source.surfaceCount, allocator);
			smodels.unknownD8 = copied_bytes(source.clutterCollectionGPUData, source.clutterCollectionCount, allocator);

			const auto expansions = allocator.allocate_array<target::GfxWorldStaticModelExpansion>(source.modelCount);
			for (auto i = 0u; i < source.modelCount; i++)
			{
				convert_static_model_expansion(source.smodelExpansionData[i], expansions[i]);
			}
			smodels.unknownF8 = reinterpret_cast<unsigned char*>(expansions);

			smodels.unknown108 = copied_bytes(source.smodelSurfMatIndirection, source.surfaceCount, allocator);
			smodels.unknown120 = copied_bytes(source.smodelSurfUGBIndirection, source.surfaceCount, allocator);

			if (source.splinedModelInstanceCount || source.clutterTintCount)
			{
				ZONETOOL_WARNING("gfxworld \"%s\": %u splined models and %u clutter tints are not converted", asset->name,
					source.splinedModelInstanceCount, source.clutterTintCount);
			}
		}

		void convert_aabb_tree(const GfxWorld* asset, target::GfxWorld* result, utils::memory::allocator& allocator)
		{
			auto& planes = result->dpvsPlanes;
			const auto surface_count = result->surfaces.unknown4;
			const auto smodel_count = std::min(result->smodels.unknown8, 0xFFFFu);

			const auto root = allocator.allocate<target::GfxWorldAabbNode>();
			std::memcpy(&root->bounds, &asset->bounds, sizeof(root->bounds));
			root->startSurfIndex = 0;
			root->endSurfIndex = surface_count;
			root->startSmodelIndex = 0;
			root->endSmodelIndex = static_cast<unsigned short>(smodel_count);

			const auto surface_indices = allocator.allocate_array<unsigned int>(surface_count);
			for (auto i = 0u; i < surface_count; i++)
			{
				surface_indices[i] = i;
			}

			const auto smodel_indices = allocator.allocate_array<unsigned short>(smodel_count);
			for (auto i = 0u; i < smodel_count; i++)
			{
				smodel_indices[i] = static_cast<unsigned short>(i);
			}

			planes.unknown10Count = 1; // 0x4c0b9dc
			planes.unknown18Count = surface_count;
			planes.unknown20Count = smodel_count;
			planes.unknown10 = root;
			planes.unknown18 = surface_indices;
			planes.unknown20 = smodel_indices;
		}

		void convert_lights(const GfxWorld* asset, target::GfxWorld* result, utils::memory::allocator& allocator)
		{
			auto& cells = result->unknown1540;
			cells.lastSunPrimaryLightIndex = asset->lastSunPrimaryLightIndex;
			cells.primaryLightCount = asset->primaryLightCount;
			cells.firstMutablePrimaryLight = asset->firstMutablePrimaryLight;
			cells.mutablePrimaryLightCount = asset->mutablePrimaryLightCount;
			cells.firstStaticScriptablesPrimaryLight = asset->firstStaticScriptablesPrimaryLight;
			cells.staticScriptablesPrimaryLightCount = asset->staticScriptablesPrimaryLightCount;
			cells.firstStaticScriptablePrimaryLight = asset->firstStaticScriptablePrimaryLight;
			cells.staticScriptablePrimaryLightCount = asset->staticScriptablePrimaryLightCount;
			cells.firstMovingScriptablePrimaryLight = asset->firstMovingScriptablePrimaryLight;
			cells.movingScriptablePrimaryLightCount = asset->movingScriptablePrimaryLightCount;
			cells.staticSpotOmniPrimaryLightCountAligned = asset->staticSpotOmniPrimaryLightCountAligned;
			cells.shadowBitsArrayPitch = asset->shadowBitsArrayPitch;
			result->unknown20 = asset->lastSunPrimaryLightIndex;

			result->unknown2328 = allocator.allocate_array<target::GfxWorldUnknown2328>(asset->primaryLightCount);
			for (auto i = 0u; asset->shadowGeomOptimized && i < asset->primaryLightCount; i++)
			{
				const auto& geometry = asset->shadowGeomOptimized[i];
				auto& entry = result->unknown2328[i];
				entry.unknown0 = geometry.smodelCount;
				entry.unknown2 = geometry.surfaceCount;
				entry.unknown8 = copied_bytes(geometry.smodelIndex, geometry.smodelCount, allocator);
				entry.unknown10 = copied_bytes(geometry.sortedSurfIndex, geometry.surfaceCount, allocator);
			}
		}

		void convert_reflection_probes(const GfxWorld* asset, target::GfxWorld* result, utils::memory::allocator& allocator)
		{
			const auto& source = asset->draw.reflectionProbeData;
			auto& probes = result->reflectionProbes;
			const auto probe_count = source.reflectionProbeCount;
			const auto instance_count = source.reflectionProbeInstanceCount;

			const auto array_image = source.reflectionProbeArrayImage_octahedron
				? source.reflectionProbeArrayImage_octahedron
				: source.reflectionProbeArrayImage;
			if (const auto image = image_reference(array_image, allocator))
			{
				probes.unknown20 = 1;
				probes.unknown28 = allocator.allocate_array<target::GfxImage*>(1);
				probes.unknown28[0] = image;
			}

			if (!probe_count)
			{
				return;
			}

			const auto out_probes = allocator.allocate_array<target::GfxWorldReflectionProbe>(probe_count);
			std::vector<unsigned short> ordered_instances;
			ordered_instances.reserve(instance_count);
			std::vector<bool> emitted(instance_count, false);

			for (auto i = 0u; i < probe_count; i++)
			{
				auto& out = out_probes[i];
				out.probeRelightingIndex = 0xFFFF; // 0x4dd4725
				out.probeImageIndirection = 0xFFF00000u | i;

				if (!source.reflectionProbes)
				{
					continue;
				}

				const auto& in = source.reflectionProbes[i];
				std::memcpy(out.origin, in.origin, sizeof(out.origin));
				std::memcpy(out.angles, in.angles, sizeof(out.angles));
				out.startInstance = static_cast<unsigned short>(ordered_instances.size());

				for (auto j = 0u; in.probeInstances && j < in.probeInstanceCount; j++)
				{
					const auto index = in.probeInstances[j];
					if (index < instance_count)
					{
						ordered_instances.push_back(index);
						emitted[index] = true;
					}
				}

				out.endInstance = static_cast<unsigned short>(ordered_instances.size());
			}

			for (auto i = 0u; i < instance_count; i++)
			{
				if (!emitted[i])
				{
					ordered_instances.push_back(static_cast<unsigned short>(i));
				}
			}

			const auto out_instance_count = source.reflectionProbeInstances ? static_cast<unsigned int>(ordered_instances.size()) : 0u;
			const auto out_instances = out_instance_count
				? allocator.allocate_array<target::GfxWorldReflectionProbeInstance>(out_instance_count)
				: nullptr;

			for (auto i = 0u; i < out_instance_count; i++)
			{
				const auto& in = source.reflectionProbeInstances[ordered_instances[i]];
				auto& out = out_instances[i];
				std::memcpy(out.probePosition, in.probePosition, sizeof(out.probePosition));
				out.probeImageIndex = in.probeImageIndex;
				out.lodLevel = in.lodLevel;
				out.flags = in.flags;
				std::memcpy(out.probeRotation, in.probeRotation, sizeof(out.probeRotation));
				std::memcpy(&out.volumeObb, &in.volumeObb, sizeof(out.volumeObb));
				out.priority = in.priority;
				std::memcpy(out.feather, in.feather, sizeof(out.feather));
				std::memcpy(out.expandProjectionNeg, in.expandProjectionNeg, sizeof(out.expandProjectionNeg));
				std::memcpy(out.expandProjectionPos, in.expandProjectionPos, sizeof(out.expandProjectionPos));
				out.unknown98 = 1.0f;
			}

			probes.unknown4 = probe_count;
			probes.unknown18 = out_probes;
			probes.unknown68 = out_instance_count;
			probes.unknown70 = out_instances;
			probes.unknown88 = source.reflectionProbeSH
				? copied_bytes(source.reflectionProbeSH, 4 * probe_count, allocator)
				: zeroed_bytes<unsigned char>(0x90 * probe_count, allocator);
		}

		void convert_heightfields(const GfxWorld* asset, target::GfxWorld* result, utils::memory::allocator& allocator)
		{
			if (asset->heightfieldCount > 0 && asset->heightfields)
			{
				const auto count = static_cast<unsigned int>(asset->heightfieldCount);
				const auto entries = allocator.allocate_array<target::GfxWorldUnknown1A70>(count);
				for (auto i = 0u; i < count; i++)
				{
					const auto& in = asset->heightfields[i];
					auto& out = entries[i];
					std::memcpy(&out.bounds, &in.bounds, sizeof(out.bounds));
					std::memcpy(out.lookupMatrix, in.lookupMatrix, sizeof(out.lookupMatrix));
					out.unknown58 = image_reference(in.image, allocator);
				}

				result->unknown1A68 = count; // 0x4e55f4d
				result->unknown1A70 = entries;
				return;
			}

			const auto entry = allocator.allocate<target::GfxWorldUnknown1A70>();
			std::memcpy(&entry->bounds, &asset->bounds, sizeof(entry->bounds));
			std::memcpy(entry->lookupMatrix, asset->outdoorLookupMatrix, sizeof(entry->lookupMatrix));
			entry->unknown58 = image_reference(asset->outdoorImage, allocator);

			result->unknown1A68 = 1;
			result->unknown1A70 = entry;
		}

		void convert_dpvs(const GfxWorld* asset, target::GfxWorld* result, utils::memory::allocator& allocator)
		{
			auto& dpvs = result->dpvs;
			dpvs.unknown0 = (asset->smodels.instanceCount + 31) / 32;
			dpvs.unknown4 = (asset->surfaces.count + 31) / 32;

			for (std::size_t i = 0; i < std::size(dpvs.unknown48); i++)
			{
				if (i < 4 || i >= 36)
				{
					dpvs.unknown48[i] = zeroed_bytes<unsigned int>(dpvs.unknown0, allocator);
					dpvs.unknown248[i] = zeroed_bytes<unsigned int>(dpvs.unknown4, allocator);
				}
			}

			dpvs.unknown478 = zeroed_bytes<unsigned int>(dpvs.unknown4, allocator);

			dpvs.unknown18 = (result->unknown1540.primaryLightCount + 31) / 32;
			dpvs.unknown450 = zeroed_bytes<unsigned int>(dpvs.unknown18, allocator);
			dpvs.unknown1C = (result->reflectionProbes.unknown68 + 31) / 32;
			dpvs.unknown458 = zeroed_bytes<unsigned int>(dpvs.unknown1C, allocator);

			dpvs.unknown20 = 2 * result->unknown1540.staticSpotOmniPrimaryLightCountAligned;
			dpvs.unknown488 = zeroed_bytes<unsigned int>(dpvs.unknown20, allocator);
			dpvs.unknown24 = 64 * 0x56; // 0x4dc6460
			dpvs.unknown490 = zeroed_bytes<unsigned int>(dpvs.unknown24, allocator);
			dpvs.unknown28 = dpvs.unknown24 * dpvs.unknown18;
			dpvs.unknown498 = zeroed_bytes<unsigned int>(dpvs.unknown28, allocator);
		}

		void convert_transient_zones(const GfxWorld* asset, target::GfxWorld* result, utils::memory::allocator& allocator)
		{
			auto count = 0u;
			for (auto i = 0u; i < std::size(asset->draw.transientZones) && i < std::size(result->transientZones); i++)
			{
				const auto zone = asset->draw.transientZones[i];
				if (!zone || !zone->name)
				{
					continue;
				}

				result->transientZones[i] = allocator.allocate<target::GfxWorldTransientZone>();
				result->transientZones[i]->name = target::xhash_named(zone->name);
				count++;
			}

			const auto zone_lightmaps = allocator.allocate_array<unsigned short>(0x600);
			std::fill_n(zone_lightmaps, 0x600, static_cast<unsigned short>(0xFFFF));
			result->unknown24E8.unknown40 = reinterpret_cast<unsigned char*>(zone_lightmaps);

			if (!count)
			{
				ZONETOOL_WARNING("gfxworld \"%s\" has no transient zones", asset->name);
			}
		}

		void convert_light_tree(const GfxWorld* asset, target::GfxWorld* result, utils::memory::allocator& allocator)
		{
			auto& tree = result->unknown2330;
			tree.unknown0 = 1;
			tree.unknown2 = 2;
			std::memcpy(tree.unknown8, &asset->bounds, sizeof(tree.unknown8));

			const auto root = allocator.allocate<target::GfxWorldLightTreeNode>();
			root->split = static_cast<unsigned int>(std::lround(asset->bounds.midPoint[0]) + 0x80000);
			root->axis = 0;
			root->children[0] = 0x8000;
			root->children[1] = 0x8001;
			tree.unknown20 = reinterpret_cast<unsigned char*>(root);
			tree.unknown28 = zeroed_bytes<unsigned int>(tree.unknown2, allocator);

			ZONETOOL_WARNING("gfxworld \"%s\": the static light tree has no lights, the static primary lights are not converted", asset->name);
		}

		void warn_dropped_data(const GfxWorld* asset)
		{
			ZONETOOL_WARNING("gfxworld \"%s\": umbra, cells, brush models, the light grid, decal volumes and volumetrics are not converted, culling is off", asset->name);
		}
	}

	namespace gfxworld
	{
		target::GfxWorld* convert(const GfxWorld* asset, utils::memory::allocator& allocator)
		{
			const auto result = allocator.allocate<target::GfxWorld>();
			result->name = target::xhash_named(map_name(asset->name));
			result->baseName = asset->baseName;

			convert_bounds(asset->bounds, result);
			convert_surfaces(asset, result, allocator);
			convert_static_models(asset, result, allocator);
			convert_aabb_tree(asset, result, allocator);
			convert_lights(asset, result, allocator);

			result->unknown1990 = 1;
			result->unknown1998 = copied_bytes(&asset->outdoorLookupMatrix[0][0], 16, allocator);

			convert_reflection_probes(asset, result, allocator);
			result->unknown1A38.unknown0 = image_reference(asset->draw.iesLookupTexture, allocator); // 0x4bad541
			convert_heightfields(asset, result, allocator);
			convert_dpvs(asset, result, allocator);
			convert_light_tree(asset, result, allocator);
			convert_transient_zones(asset, result, allocator);
			warn_dropped_data(asset);
			return result;
		}

		void dump(GfxWorld* asset)
		{
			utils::memory::allocator allocator;
			const auto converted = convert(asset, allocator);
			zonetool::iw9::gfx_world::dump(converted);
			add_csv_row("gfx_map", map_name(asset->name));
		}
	}

	namespace gfxworldtransientzone
	{
		namespace
		{
			const GfxWorld* find_world(const GfxWorldTransientZone* asset)
			{
				const GfxWorld* result = nullptr;
				db_enum_assets(ASSET_TYPE_GFXWORLD, [&](void* header)
				{
					const auto world = static_cast<const GfxWorld*>(header);
					const auto index = asset->transientZoneIndex;
					if (!result && index < std::size(world->draw.transientZones) && world->draw.transientZones[index]
						&& world->draw.transientZones[index]->name && !std::strcmp(world->draw.transientZones[index]->name, asset->name))
					{
						result = world;
					}
				});

				return result;
			}

			void convert_draw_verts(const GfxWorldTransientZone* asset, target::GfxWorldTransientZone* result, utils::memory::allocator& allocator)
			{
				const auto& source = asset->drawVerts;
				auto& verts = result->drawVerts;

				verts.indexCount = source.indexCount;
				verts.indices = allocator.allocate_array<unsigned short>((source.indexCount + 1) & ~1u);
				std::memcpy(verts.indices, source.indices, sizeof(unsigned short) * source.indexCount);

				const auto world = find_world(asset);
				if (!world)
				{
					ZONETOOL_WARNING("transient zone \"%s\": no gfxworld is loaded, the vertex data and the tri clusters are not written", asset->name);
					return;
				}

				const auto geometry = build_zone_geometry(world, asset->transientZoneIndex, source);

				verts.posDataSize = static_cast<unsigned int>(geometry.data.size());
				verts.posData = allocator.allocate_array<char>((geometry.data.size() + 3) & ~3ull);
				std::memcpy(verts.posData, geometry.data.data(), geometry.data.size());

				verts.unknown20Count = static_cast<unsigned int>(geometry.clusters.size());
				verts.unknown20 = allocator.allocate_array<char>(sizeof(target::GfxWorldTriCluster) * geometry.clusters.size());
				std::memcpy(verts.unknown20, geometry.clusters.data(), sizeof(target::GfxWorldTriCluster) * geometry.clusters.size());
			}

			void convert_raw_image(const GfxImageRaw& source, target::GfxImageRaw& result)
			{
				const auto format = gfximage::convert_format(source.desc.format);
				const auto flags = gfximage::convert_flags(source.desc.flags);
				if (!format || !flags)
				{
					return;
				}

				result.desc.format = static_cast<target::GfxPixelFormat>(*format);
				result.desc.flags = *flags;
				result.desc.totalSize = source.desc.totalSize;
				result.desc.width = source.desc.width;
				result.desc.height = source.desc.height;
				result.desc.depth = source.desc.depth;
				result.desc.numElements = source.desc.numElements;
				result.desc.levelCount = source.desc.levelCount;
				result.pixels = source.pixels;
			}

			target::GfxLightmapAtlasDataTemp* convert_lightmaps(const GfxLightmapAtlasDataTemp* source, utils::memory::allocator& allocator)
			{
				if (!source)
				{
					return nullptr;
				}

				const auto result = allocator.allocate<target::GfxLightmapAtlasDataTemp>();
				result->transientZone = source->transientZone;
				result->numLightmaps = source->numLightmaps;
				result->firstLightmapIndex = source->firstLightmapIndex;
				result->lightmapType = static_cast<target::GfxLightmapType>(source->lightmapType);

				for (auto i = 0u; i < std::size(source->lightmaps); i++)
				{
					for (auto t = 0u; t < std::size(source->lightmaps[i].textures); t++)
					{
						convert_raw_image(source->lightmaps[i].textures[t], result->lightmaps[i].textures[t]);
					}
				}

				return result;
			}

			target::GfxTransientReflectionProbes* convert_reflection_probes(const GfxReflectionProbeTransientData* source, utils::memory::allocator& allocator)
			{
				if (!source)
				{
					return nullptr;
				}

				const auto result = allocator.allocate<target::GfxTransientReflectionProbes>();
				result->probeCount = source->reflectionProbeInstanceCount;
				result->bucketCount = source->exclusiveProbeBucketCount;
				result->instances = allocator.allocate_array<unsigned short>(result->probeCount);
				std::memcpy(result->instances, source->reflectionProbeInstances, sizeof(unsigned short) * result->probeCount);
				result->probes = allocator.allocate_array<char>(0x9C * result->probeCount);

				result->buckets = allocator.allocate_array<target::GfxImageReflectionProbe>(result->bucketCount);
				for (auto i = 0u; i < result->bucketCount; i++)
				{
					result->buckets[i].totalSize = source->exclusiveProbeBuckets[i].totalSize;
					result->buckets[i].elementCount = source->exclusiveProbeBuckets[i].elementCount;
					result->buckets[i].pixels = source->exclusiveProbeBuckets[i].pixels;
				}

				return result;
			}
		}

		target::GfxWorldTransientZone* convert(const GfxWorldTransientZone* asset, utils::memory::allocator& allocator)
		{
			const auto result = allocator.allocate<target::GfxWorldTransientZone>();
			result->name = target::xhash_named(asset->name);
			result->unknown8 = allocator.allocate_array<char>(0x10);

			convert_draw_verts(asset, result, allocator);

			if (asset->collectionCount)
			{
				result->collections = allocator.allocate<target::GfxTransientCollections>();
				result->collections->collectionCount = asset->collectionCount;
				result->collections->collections = allocator.allocate_array<unsigned short>(asset->collectionCount);
				std::memcpy(result->collections->collections, asset->collections, sizeof(unsigned short) * asset->collectionCount);
			}

			result->tempLightmapData = convert_lightmaps(asset->tempLightmapData, allocator);
			result->reflectionProbes = convert_reflection_probes(asset->reflectionProbes, allocator);

			ZONETOOL_WARNING("transient zone \"%s\": the light grid, decal volumes and the sun shadow are not converted", asset->name);
			return result;
		}

		void dump(GfxWorldTransientZone* asset)
		{
			utils::memory::allocator allocator;
			const auto converted = convert(asset, allocator);
			zonetool::iw9::gfx_world_transient_zone::dump(converted);
			add_csv_row("gfx_map_trzone", asset->name);
		}
	}
}
