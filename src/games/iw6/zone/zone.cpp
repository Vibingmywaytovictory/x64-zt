#include <std_include.hpp>
#include "iw6.hpp"
#include "zone.hpp"
#include "loader.hpp"
#include <formats/csv.hpp>
#include <formats/imagefile.hpp>

#include <utils/flags.hpp>
#include <utils/io.hpp>

#include <execution>

#pragma warning( push )
#pragma warning( disable : 4459 )
#include <DirectXTex.h>
#pragma warning( pop )

#include <formats/iwi/iw5_normal_map.hpp>

#define FF_VERSION 565
#define FF_HEADER "IWffu100"

#define CUSTOM_IMAGEFILE_INDEX 69

namespace zonetool::iw6
{
	asset_interface* zone_interface::find_asset(std::int32_t type, const std::string& requested)
	{
		const std::string name = renames::apply(type, requested);
		if (name.empty())
		{
			return nullptr;
		}

		for (std::size_t idx = 0; idx < m_assets.size(); idx++)
		{
			if (m_assets[idx]->type() == type && m_assets[idx]->name() == name)
			{
				return m_assets[idx].get();
			}
		}

		return nullptr;
	}

	void* zone_interface::get_asset_pointer(std::int32_t type, const std::string& requested)
	{
		const std::string name = renames::apply(type, requested);
		if (name.empty())
		{
			return nullptr;
		}

		std::string ref_name = "," + name;
		if (name.starts_with(","))
		{
			ref_name = name;
			ref_name.erase(0, 1);
		}

		for (std::size_t idx = 0; idx < m_assets.size(); idx++)
		{
			if (m_assets[idx]->type() == type && (m_assets[idx]->name() == name || m_assets[idx]->name() == ref_name))
			{
				if (this->m_writing != SIZE_MAX && idx >= this->m_writing)
				{
					const auto& from = this->m_assets[this->m_writing];
					ZONETOOL_FATAL("%s \"%s\" (asset %zu) references %s \"%s\" at asset %zu%s: the engine would read its still unloaded slot",
						type_to_string(XAssetType(from->type())), from->name().data(), this->m_writing,
						type_to_string(XAssetType(type)), m_assets[idx]->name().data(), idx,
						idx == this->m_writing ? " (self reference)" : "");
				}

				auto ptr = reinterpret_cast<void*>(0xFDFDFDF300000000 + (this->m_assetbase + ((16 * idx) + 8) + 1));
				return ptr;
			}
		}

		if (this->m_writing != SIZE_MAX)
		{
			const auto& from = this->m_assets[this->m_writing];
			ZONETOOL_WARNING("%s \"%s\" references %s \"%s\", which is not in the zone: written as NULL",
				type_to_string(XAssetType(from->type())), from->name().data(),
				type_to_string(XAssetType(type)), name.data());
		}

		return nullptr;
	}

	namespace
	{
		std::string asset_key(std::int32_t type, const std::string& name)
		{
			const auto* type_name = (type >= 0 && type < ASSET_TYPE_COUNT) ? type_to_string(XAssetType(type)) : "?";
			return std::string(type_name) + ":" + name;
		}
	}

	void zone_interface::not_while_writing(std::int32_t type, const std::string& name)
	{
		if (this->m_writing != SIZE_MAX)
		{
			const auto& from = this->m_assets[this->m_writing];
			ZONETOOL_FATAL("%s is added while %s \"%s\" is written: the asset table is already out, it would never be written",
				asset_key(type, name).data(), type_to_string(XAssetType(from->type())), from->name().data());
		}
	}

	void zone_interface::begin_adding(std::int32_t type, const std::string& name)
	{
		const auto key = asset_key(type, name);
		const auto cycle = std::find(this->m_adding.begin(), this->m_adding.end(), key);
		if (cycle != this->m_adding.end())
		{
			std::string chain;
			for (auto it = cycle; it != this->m_adding.end(); ++it)
			{
				chain += *it + " -> ";
			}
			chain += key;
			ZONETOOL_FATAL("dependency cycle %s: every asset must be written after the assets it references", chain.data());
		}

		this->m_adding.push_back(key);
	}

	void zone_interface::add_asset_of_type_by_pointer(std::int32_t type, void* pointer)
	{
		if (!pointer)
		{
			return;
		}

		const std::string& name = get_asset_name(XAssetType(type), pointer);
		this->not_while_writing(type, name);

		for (std::size_t idx = 0; idx < m_assets.size(); idx++)
		{
			if (m_assets[idx]->type() == type && m_assets[idx]->name() == name)
			{
				return;
			}
		}

#define ADD_ASSET_PTR(__type__, ___) \
		if (type == __type__) \
		{ \
			auto asset = std::make_shared < ___ >(); \
			asset->init(pointer, this->m_zonemem.get()); \
			asset->load_depending(this); \
			m_assets.push_back(asset); \
		}

		this->begin_adding(type, renames::apply(type, name));

		try
		{
			// declare asset interfaces
			ADD_ASSET_PTR(ASSET_TYPE_MENU, menu_def);
			ADD_ASSET_PTR(ASSET_TYPE_LOCALIZE_ENTRY, localize);
		}
		catch (std::exception& ex)
		{
			ZONETOOL_FATAL("A fatal exception occured while adding asset \"%s\" of type %s, exception was: \n%s",
				name.data(), type_to_string(XAssetType(type)), ex.what());
		}

		this->m_adding.pop_back();
	}

	void zone_interface::add_asset_of_type(std::int32_t type, const std::string& requested)
	{
		this->not_while_writing(type, requested);

		auto name = renames::apply(type, requested);

		if (name.empty() &&
			type != ASSET_TYPE_IMPACT_FX &&
			type != ASSET_TYPE_SURFACE_FX)
		{
			return;
		}

		if (ignore_assets.find(std::make_pair(static_cast<std::uint32_t>(type), name)) != ignore_assets.end())
		{
			if (!name.starts_with(","))
			{
				name = ","s + name;
			}
		}

		if (get_asset_pointer(type, name))
		{
			return;
		}

#define ADD_ASSET(__type__, ___) \
		if (type == __type__) \
		{ \
			auto asset = std::make_shared < ___ >(); \
			asset->init(name, this->m_zonemem.get()); \
			if (!asset->pointer() && !asset->referenced()) \
			{ \
				ZONETOOL_WARNING("%s \"%s\" not found, adding it as a reference", type_to_string(XAssetType(type)), name.data()); 				default_assets::add(type, name); \
				asset->init(","s + name, this->m_zonemem.get()); \
			} \
			asset->load_depending(this); \
			m_assets.push_back(asset); \
		}

		this->begin_adding(type, name);

		try
		{
			// declare asset interfaces
			ADD_ASSET(ASSET_TYPE_DOPPLER_PRESET, doppler_preset);
			ADD_ASSET(ASSET_TYPE_FX, fx_effect_def);
			ADD_ASSET(ASSET_TYPE_PARTICLE_SIM_ANIMATION, fx_particle_sim_animation);
			ADD_ASSET(ASSET_TYPE_IMAGE, gfx_image);
			ADD_ASSET(ASSET_TYPE_LIGHT_DEF, gfx_light_def);
			ADD_ASSET(ASSET_TYPE_IMPACT_FX, impact_fx);
			ADD_ASSET(ASSET_TYPE_LOADED_SOUND, loaded_sound);
			ADD_ASSET(ASSET_TYPE_LOCALIZE_ENTRY, localize);
			ADD_ASSET(ASSET_TYPE_LPF_CURVE, lpf_curve);
			ADD_ASSET(ASSET_TYPE_LUA_FILE, lua_file);
			ADD_ASSET(ASSET_TYPE_MAP_ENTS, map_ents);
			ADD_ASSET(ASSET_TYPE_MATERIAL, material);
			ADD_ASSET(ASSET_TYPE_NET_CONST_STRINGS, net_const_strings);
			ADD_ASSET(ASSET_TYPE_RAWFILE, rawfile);
			ADD_ASSET(ASSET_TYPE_REVERB_CURVE, reverb_curve);
			ADD_ASSET(ASSET_TYPE_REVERB_PRESET, reverb_preset);
			ADD_ASSET(ASSET_TYPE_SCRIPTABLE, scriptable_def);
			ADD_ASSET(ASSET_TYPE_SCRIPTFILE, scriptfile);
			ADD_ASSET(ASSET_TYPE_SOUND, sound);
			ADD_ASSET(ASSET_TYPE_SOUND_CURVE, sound_curve);
			ADD_ASSET(ASSET_TYPE_SNDDRIVER_GLOBALS, sound_driver_globals);
			ADD_ASSET(ASSET_TYPE_STRINGTABLE, string_table);
			ADD_ASSET(ASSET_TYPE_STRUCTURED_DATA_DEF, structured_data_def_set);
			ADD_ASSET(ASSET_TYPE_SURFACE_FX, surface_fx);
			ADD_ASSET(ASSET_TYPE_TECHNIQUE_SET, techset);
			ADD_ASSET(ASSET_TYPE_TRACER, tracer_def);
			ADD_ASSET(ASSET_TYPE_FONT, font_def);
			ADD_ASSET(ASSET_TYPE_VEHICLE, vehicle_def);
			ADD_ASSET(ASSET_TYPE_ATTACHMENT, weapon_attachment);
			ADD_ASSET(ASSET_TYPE_WEAPON, weapon_def);
			ADD_ASSET(ASSET_TYPE_XANIMPARTS, xanim_parts);
			ADD_ASSET(ASSET_TYPE_XMODEL, xmodel);
			ADD_ASSET(ASSET_TYPE_XMODEL_SURFS, xsurface);

			ADD_ASSET(ASSET_TYPE_LEADERBOARD, leaderboard);

			ADD_ASSET(ASSET_TYPE_EQUIPMENT_SND_TABLE, equip_snd_table);
			ADD_ASSET(ASSET_TYPE_VECTORFIELD, vector_field);
			ADD_ASSET(ASSET_TYPE_ANIMCLASS, anim_class);
			ADD_ASSET(ASSET_TYPE_COLORIZATION, colorization);
			ADD_ASSET(ASSET_TYPE_COLORIZATIONSET, colorization_set);
			ADD_ASSET(ASSET_TYPE_TONEMAPPING, tonemapping);

			ADD_ASSET(ASSET_TYPE_PHYSCOLLMAP, phys_collmap);
			ADD_ASSET(ASSET_TYPE_PHYSPRESET, phys_preset);

			ADD_ASSET(ASSET_TYPE_COMPUTESHADER, compute_shader);
			ADD_ASSET(ASSET_TYPE_DOMAINSHADER, domain_shader);
			ADD_ASSET(ASSET_TYPE_HULLSHADER, hull_shader);
			ADD_ASSET(ASSET_TYPE_PIXELSHADER, pixel_shader);
			ADD_ASSET(ASSET_TYPE_VERTEXDECL, vertex_decl);
			ADD_ASSET(ASSET_TYPE_VERTEXSHADER, vertex_shader);

			ADD_ASSET(ASSET_TYPE_MENULIST, menu_list);

			ADD_ASSET(ASSET_TYPE_PATHDATA, path_data);
			ADD_ASSET(ASSET_TYPE_CLIPMAP, clip_map);
			ADD_ASSET(ASSET_TYPE_COMWORLD, com_world);
			ADD_ASSET(ASSET_TYPE_FXWORLD, fx_world);
			ADD_ASSET(ASSET_TYPE_GFXWORLD, gfx_world);
			ADD_ASSET(ASSET_TYPE_GLASSWORLD, glass_world);
		}
		catch (std::exception& ex)
		{
			ZONETOOL_FATAL("A fatal exception occured while adding asset \"%s\" of type %s, exception was: \n%s",
				name.data(), type_to_string(XAssetType(type)), ex.what());
		}

		this->m_adding.pop_back();
	}

	std::int32_t zone_interface::get_type_by_name(const std::string& type)
	{
		return type_to_int(type);
	}

	void zone_interface::add_asset_of_type(const std::string& type, const std::string& name)
	{
		std::int32_t itype = type_to_int(type);
		this->add_asset_of_type(itype, name);
	}

	void zone_interface::convert_normal_maps()
	{
		const auto start = GetTickCount64();

		struct usage
		{
			bool normal = false;
			std::vector<material::image_binding*> others;
		};
		std::unordered_map<gfx_image*, usage> usages;
		std::vector<gfx_image*> order;
		for (auto& binding : material::image_bindings)
		{
			const auto [it, inserted] = usages.try_emplace(binding.image);
			if (inserted)
			{
				order.push_back(binding.image);
			}

			if (binding.semantic == 5)
			{
				it->second.normal = true;
			}
			else
			{
				it->second.others.push_back(&binding);
			}
		}

		std::vector<iwi::iw5_normal_map::job> jobs;
		std::vector<GfxImage*> converted;
		std::size_t copies = 0;
		for (auto* img : order)
		{
			const auto& use = usages[img];
			auto* image = static_cast<GfxImage*>(img->pointer());
			if (!use.normal || img->referenced() || !img->loaded_from_disk || image == nullptr || image->pixelData == nullptr ||
				image->streamed || image->imageFormat != DXGI_FORMAT_BC3_UNORM || material::fixed_nml_images_map.contains(image))
			{
				continue;
			}

			if (image->depth > 1)
			{
				ZONETOOL_WARNING("Normal map \"%s\" is a volume texture, kept as BC3", img->name().data());
				continue;
			}

			// cube faces and array elements each repeat the whole mip chain (DDS order)
			const unsigned int items = (image->mapType == MAPTYPE_CUBE ? 6u : 1u) *
				std::max(1u, static_cast<unsigned int>(image->numElements));
			std::vector<iwi::iw5_normal_map::job> image_jobs;
			if (!iwi::iw5_normal_map::plan(image->pixelData, image->dataLen1, image->width, image->height,
				image->levelCount, items, image_jobs))
			{
				ZONETOOL_WARNING("Normal map \"%s\": %u bytes do not match %ux%u with %u mips, kept as BC3",
					img->name().data(), image->dataLen1, image->width, image->height, image->levelCount);
				continue;
			}

			if (!use.others.empty())
			{
				const auto rebindable = std::all_of(use.others.begin(), use.others.end(),
					[](const material::image_binding* binding) { return binding->rebindable; });
				if (!rebindable)
				{
					ZONETOOL_WARNING("Normal map \"%s\" is also bound with semantic %u by a game material, kept as BC3",
						img->name().data(), static_cast<unsigned int>(use.others.front()->semantic));
					continue;
				}

				const auto copy_name = img->name() + "_bc3copy";
				if (this->find_asset(ASSET_TYPE_IMAGE, copy_name) == nullptr)
				{
					auto* copy = this->m_zonemem->allocate<GfxImage>();
					*copy = *image;
					copy->name = this->m_zonemem->duplicate_string(copy_name);
					copy->pixelData = this->m_zonemem->allocate<unsigned char>(image->dataLen1);
					std::memcpy(copy->pixelData, image->pixelData, image->dataLen1);
					copy->semantic = use.others.front()->semantic;

					auto asset = std::make_shared<gfx_image>();
					asset->init(copy, this->m_zonemem.get());

					const auto original = std::find_if(this->m_assets.begin(), this->m_assets.end(),
						[img](const std::shared_ptr<asset_interface>& entry) { return entry.get() == img; });
					if (original == this->m_assets.end())
					{
						ZONETOOL_FATAL("Normal map \"%s\" is not in the asset list", img->name().data());
					}

					this->m_assets.insert(original + 1, asset);
				}

				for (auto* binding : use.others)
				{
					binding->texture->u.image->name = this->m_zonemem->duplicate_string(copy_name);
				}

				image->semantic = 5;
				copies++;
				ZONETOOL_INFO("Normal map \"%s\" is also bound with semantic %u: those bindings use the unconverted copy \"%s\"",
					img->name().data(), static_cast<unsigned int>(use.others.front()->semantic), copy_name.data());
			}

			jobs.insert(jobs.end(), image_jobs.begin(), image_jobs.end());
			converted.push_back(image);
		}

		if (converted.empty())
		{
			return;
		}

		std::atomic<std::size_t> failed = 0;
		std::for_each(std::execution::par, jobs.begin(), jobs.end(), [&](const iwi::iw5_normal_map::job& job)
		{
			if (!iwi::iw5_normal_map::convert(job))
			{
				failed++;
			}
		});

		if (failed)
		{
			ZONETOOL_FATAL("Converting MW3 normal maps to BC5 failed for %zu of %zu blocks of work", failed.load(), jobs.size());
		}

		for (auto* image : converted)
		{
			image->imageFormat = DXGI_FORMAT_BC5_SNORM;
			material::fixed_nml_images_map[image] = image->name;
		}

		ZONETOOL_INFO("Converted %zu MW3 normal maps to BC5_SNORM (%zu jobs, %zu copies kept for other semantics) in %llu msec",
			converted.size(), jobs.size(), copies, GetTickCount64() - start);
	}

	void zone_interface::build(zone_buffer* buf)
	{
		buf->init_streams(7);

		[[maybe_unused]] const auto start_time = GetTickCount64();

		ZONETOOL_INFO("Compiling fastfile \"%s\"...", this->name_.data());

		constexpr std::size_t num_streams = 7;
		XZoneMemory<num_streams> mem;

		std::size_t headersize = sizeof(XZoneMemory<num_streams>);
		memset(&mem, 0, headersize);

		auto zone = buf->at<XZoneMemory<num_streams>>();

		{
			this->convert_normal_maps();

			std::size_t streamed_now = 0;
			std::vector<gfx_image*> images;
			for (std::size_t i = 0; i < m_assets.size(); i++)
			{
				if (m_assets[i]->type() == ASSET_TYPE_IMAGE)
				{
					const auto image = static_cast<gfx_image*>(m_assets[i].get());
					if (gfx_image::stream_images && image->make_streamed())
					{
						streamed_now++;
					}

					if (image->custom_streamed_image)
					{
						images.emplace_back(image);
					}
				}
			}

			if (gfx_image::stream_images)
			{
				ZONETOOL_INFO("Streaming %zu images through %s.pak", streamed_now, filesystem::get_fastfile().data());
			}

			if (images.size() > 0)
			{
				const auto pak_start = GetTickCount64();
				imagefile::generate(filesystem::get_fastfile(),
					CUSTOM_IMAGEFILE_INDEX, FF_VERSION, FF_HEADER, images, this->m_zonemem.get(), true);
				ZONETOOL_INFO("Imagefile took %llu msec.", GetTickCount64() - pak_start);
			}
		}

		// write zone header
		buf->write(&mem);

		std::uintptr_t zero = 0;

		// write asset types to header
		for (std::size_t i = 0; i < m_assets.size(); i++)
		{
			m_assets[i]->prepare(buf, this->m_zonemem.get());
		}

		// write scriptstring count
		std::size_t stringcount = buf->scriptstring_count();
		buf->write<std::uintptr_t>(&stringcount);
		buf->write<std::uintptr_t>(stringcount > 0 ? (&buf->data_following) : (&zero)); // pointer to scriptstrings

		// write asset count
		std::size_t asset_count = m_assets.size();
		buf->write<std::uintptr_t>(&asset_count);
		buf->write<std::uintptr_t>(asset_count > 0 ? (&buf->data_following) : (&zero)); // pointer to assets

		bool write_globals = (buf->depthstencilstatebit_count() + buf->blendstatebits_count()
			+ buf->ppas_count() + buf->poas_count() + buf->sas_count()) > 0;
		buf->write<std::uintptr_t>(write_globals ? (&buf->data_following) : (&zero)); // pointer to globals

		buf->push_stream(XFILE_BLOCK_VIRTUAL);

		// write scriptstrings
		buf->push_stream(XFILE_BLOCK_VIRTUAL);
		if (stringcount)
		{
			// write pointer for every scriptstring
			for (std::size_t idx = 0; idx < stringcount; idx++)
			{
				const auto str = buf->get_scriptstring(idx);
				if (str == nullptr)
				{
					buf->write<std::uintptr_t>(&zero);
				}
				else
				{
					buf->write<std::uintptr_t>(&buf->data_following);
				}
			}

			// write scriptstrings
			for (std::size_t idx = 0; idx < stringcount; idx++)
			{
				const auto str = buf->get_scriptstring(idx);
				if (str != nullptr)
				{
					buf->write_str(str);
				}
			}
		}
		buf->pop_stream();

		// write globals
		if (write_globals)
		{
			buf->write<std::uintptr_t>(&buf->data_following); // pointer to gfxglobals

			// parse gfxglobals
			auto mem_ = this->m_zonemem.get();
			auto globals = mem_->allocate<XGfxGlobals>();

			globals->depthStencilStateCount = static_cast<unsigned int>(buf->depthstencilstatebit_count());
			globals->depthStencilStateBits = mem_->allocate<std::uint64_t>(globals->depthStencilStateCount);
			globals->depthStencilStates = mem_->allocate<GfxZoneTableEntry>(globals->depthStencilStateCount);

			for (unsigned int i = 0; i < globals->depthStencilStateCount; i++)
			{
				globals->depthStencilStateBits[i] = buf->get_depthstencilstatebit(i);
			}

			globals->blendStateCount = static_cast<unsigned int>(buf->blendstatebits_count());
			globals->blendStateBits = mem_->allocate<GfxBlendStateBits>(globals->blendStateCount);
			globals->blendStates = mem_->allocate<GfxZoneTableEntry>(globals->blendStateCount);

			for (unsigned int i = 0; i < globals->blendStateCount; i++)
			{
				globals->blendStateBits[i][0] = buf->get_blendstatebits(i)[0];
			}
			
			globals->perPrimConstantBufferCount = static_cast<unsigned int>(buf->ppas_count());
			globals->perPrimConstantBufferSizes = mem_->allocate<unsigned int>(globals->perPrimConstantBufferCount);
			globals->perPrimConstantBuffers = mem_->allocate<GfxZoneTableEntry>(globals->perPrimConstantBufferCount);

			for (unsigned int i = 0; i < globals->perPrimConstantBufferCount; i++)
			{
				globals->perPrimConstantBufferSizes[i] = buf->get_ppas(i);
			}

			globals->perObjConstantBufferCount = static_cast<unsigned int>(buf->poas_count());
			globals->perObjConstantBufferSizes = mem_->allocate<unsigned int>(globals->perObjConstantBufferCount);
			globals->perObjConstantBuffers = mem_->allocate<GfxZoneTableEntry>(globals->perObjConstantBufferCount);

			for (unsigned int i = 0; i < globals->perObjConstantBufferCount; i++)
			{
				globals->perObjConstantBufferSizes[i] = buf->get_poas(i);
			}

			globals->stableConstantBufferCount = static_cast<unsigned int>(buf->sas_count());
			globals->stableConstantBufferSizes = mem_->allocate<unsigned int>(globals->stableConstantBufferCount);
			globals->stableConstantBuffers = mem_->allocate<GfxZoneTableEntry>(globals->stableConstantBufferCount);

			for (unsigned int i = 0; i < globals->stableConstantBufferCount; i++)
			{
				globals->stableConstantBufferSizes[i] = buf->get_sas(i);
			}

			// write gfxglobals
			auto dest = buf->write(globals);
			if (globals->depthStencilStateBits)
			{
				buf->align(3);
				buf->write(globals->depthStencilStateBits, globals->depthStencilStateCount);
				buf->clear_pointer(&dest->depthStencilStateBits);
			}
			if (globals->blendStateBits)
			{
				buf->align(3);
				buf->write(globals->blendStateBits, globals->blendStateCount);
				buf->clear_pointer(&dest->blendStateBits);
			}
			buf->push_stream(XFILE_BLOCK_RUNTIME);
			if (globals->depthStencilStates)
			{
				buf->align(3);
				auto dest_0 = buf->write(globals->depthStencilStates, globals->depthStencilStateCount);
				for (unsigned int i = 0; i < globals->depthStencilStateCount; i++)
				{
					if (globals->depthStencilStates[i].voidPtr)
					{
						buf->align(0);
						buf->write(globals->depthStencilStates[i].dataPtr, 1);
						buf->clear_pointer(&dest_0->dataPtr);
					}
				}
				buf->clear_pointer(&dest->depthStencilStates);
			}
			buf->pop_stream();
			buf->push_stream(XFILE_BLOCK_RUNTIME);
			if (globals->blendStates)
			{
				buf->align(3);
				auto dest_0 = buf->write(globals->blendStates, globals->blendStateCount);
				for (unsigned int i = 0; i < globals->blendStateCount; i++)
				{
					if (globals->blendStates[i].voidPtr)
					{
						buf->align(0);
						buf->write(globals->blendStates[i].dataPtr, 1);
						buf->clear_pointer(&dest_0->dataPtr);
					}
				}
				buf->clear_pointer(&dest->blendStates);
			}
			buf->pop_stream();
			if (globals->perPrimConstantBufferSizes)
			{
				buf->align(3);
				buf->write(globals->perPrimConstantBufferSizes, globals->perPrimConstantBufferCount);
				buf->clear_pointer(&dest->perPrimConstantBufferSizes);
			}
			if (globals->perObjConstantBufferSizes)
			{
				buf->align(3);
				buf->write(globals->perObjConstantBufferSizes, globals->perObjConstantBufferCount);
				buf->clear_pointer(&dest->perObjConstantBufferSizes);
			}
			if (globals->stableConstantBufferSizes)
			{
				buf->align(3);
				buf->write(globals->stableConstantBufferSizes, globals->stableConstantBufferCount);
				buf->clear_pointer(&dest->stableConstantBufferSizes);
			}
			buf->push_stream(XFILE_BLOCK_RUNTIME);
			if (globals->perPrimConstantBuffers)
			{
				buf->align(3);
				auto dest_0 = buf->write(globals->perPrimConstantBuffers, globals->perPrimConstantBufferCount);
				for (unsigned int i = 0; i < globals->perPrimConstantBufferCount; i++)
				{
					if (globals->perPrimConstantBuffers[i].voidPtr)
					{
						buf->align(0);
						buf->write(globals->perPrimConstantBuffers[i].dataPtr, 1);
						buf->clear_pointer(&dest_0->dataPtr);
					}
				}
				buf->clear_pointer(&dest->perPrimConstantBuffers);
			}
			buf->pop_stream();
			buf->push_stream(XFILE_BLOCK_RUNTIME);
			if (globals->perObjConstantBuffers)
			{
				buf->align(3);
				auto dest_0 = buf->write(globals->perObjConstantBuffers, globals->perObjConstantBufferCount);
				for (unsigned int i = 0; i < globals->perObjConstantBufferCount; i++)
				{
					if (globals->perObjConstantBuffers[i].voidPtr)
					{
						buf->align(0);
						buf->write(globals->perObjConstantBuffers[i].dataPtr, 1);
						buf->clear_pointer(&dest_0->dataPtr);
					}
				}
				buf->clear_pointer(&dest->perObjConstantBuffers);
			}
			buf->pop_stream();
			buf->push_stream(XFILE_BLOCK_RUNTIME);
			if (globals->stableConstantBuffers)
			{
				buf->align(3);
				auto dest_0 = buf->write(globals->stableConstantBuffers, globals->stableConstantBufferCount);
				for (unsigned int i = 0; i < globals->stableConstantBufferCount; i++)
				{
					if (globals->stableConstantBuffers[i].voidPtr)
					{
						buf->align(0);
						buf->write(globals->stableConstantBuffers[i].dataPtr, 1);
						buf->clear_pointer(&dest_0->dataPtr);
					}
				}
				buf->clear_pointer(&dest->stableConstantBuffers);
			}
			buf->pop_stream();
		}

		buf->pop_stream();
		buf->push_stream(XFILE_BLOCK_VIRTUAL);

		// align buffer
		buf->align(3);

		// set asset ptr base
		this->m_assetbase = buf->stream_offset(3);
		ZONETOOL_INFO("m_assetbase: %llu", this->m_assetbase);

		default_assets::report();

		// write asset types to header
		for (std::size_t i = 0; i < asset_count; i++)
		{
			// write asset data to zone
			auto type = static_cast<uintptr_t>(m_assets[i]->type());

			buf->write(&type);
			buf->write(&buf->data_following);
		}

		// write assets
		for (std::size_t i = 0; i < asset_count; i++)
		{
			this->m_writing = i;
			const auto asset = m_assets[i];

#ifdef DEBUG
			ZONETOOL_INFO("writing asset \"%s\" of type %s...", asset->name().data(), type_to_string(XAssetType(asset->type())));
#endif

			// push stream
			buf->push_stream(XFILE_BLOCK_TEMP);
			buf->align(3);

			// write asset
			asset->write(this, buf);

			// pop stream
			buf->pop_stream();

			if (m_assets.size() != asset_count)
			{
				ZONETOOL_FATAL("The asset list changed from %zu to %zu assets while writing %s \"%s\" (asset %zu)",
					asset_count, m_assets.size(), type_to_string(XAssetType(asset->type())), asset->name().data(), i);
			}
		}
		this->m_writing = SIZE_MAX;

		// pop stream
		buf->pop_stream();

		// update zone header
		zone->size = static_cast<std::uint64_t>(buf->size() - headersize);
		zone->externalsize = 0;

		// Update stream data
		for (int i = 0; i < num_streams; i++)
		{
			zone->streams[i] = buf->stream_offset(static_cast<std::uint8_t>(i));
		}

		m_assets.clear();
		m_assets.shrink_to_fit();
		
#ifdef DEBUG
		// Dump zone to disk (for debugging)
		//buf->save("zonetool\\_debug\\" + this->name_ + ".zone", false);
#endif

		// Compress buffer
		auto buf_compressed = buf->compress_zlib();

		const auto streamfiles_count = buf->streamfile_count();

		// Generate FF header
		XFileHeader header{0};
		strcat(header.header, FF_HEADER);
		header.version = FF_VERSION;
		header.compress = 1;
		header.compressType = DB_COMPRESSOR_ZLIB;
		header.sizeOfPointer = 8;
		header.sizeOfLong = 4;
		header.fileTimeHigh = 0;
		header.fileTimeLow = 0;
		header.imageCount = static_cast<std::uint32_t>(streamfiles_count);
		header.baseFileLen = buf_compressed.size() + sizeof(XFileHeader) + (sizeof(XStreamFile) * streamfiles_count);
		header.totalFileLen = header.baseFileLen;

		// alloc fastfile buffer
		zone_buffer fastfile(header.baseFileLen);

		// Do streamfile stuff
		if (streamfiles_count > 0)
		{
			if (streamfiles_count > 25216)
			{
				ZONETOOL_ERROR("There was an error writing the zone: Too many streamFiles!");
				return;
			}

			// Generate fastfile
			fastfile.init_streams(1);
			fastfile.write_stream(&header, sizeof(XFileHeader) - 16);

			// Write stream files
			std::uint64_t total_len = header.totalFileLen;
			for (std::size_t i = 0; i < streamfiles_count; i++)
			{
				auto* stream = reinterpret_cast<XStreamFile*>(buf->get_streamfile(i));
				fastfile.write_stream(stream, sizeof(XStreamFile));

				// not sure if this is correct, but it doesn't matter.
				total_len += (stream->offsetEnd - stream->offset);
			}
			header.totalFileLen = total_len;

			fastfile.write_stream(&header.baseFileLen, 8);
			fastfile.write_stream(&header.totalFileLen, 8);
		}
		else
		{
			// Generate fastfile
			fastfile.init_streams(1);
			fastfile.write_stream(&header, sizeof(XFileHeader));
		}

		fastfile.write(buf_compressed.data(), buf_compressed.size());
		buf_compressed.clear(); // free compressed buffer
		buf_compressed.shrink_to_fit();

		const auto path = filesystem::get_output_path() + this->name_ + ".ff";
		fastfile.save(path, false);

		ZONETOOL_INFO("Fastfile \"%s\" written to %s", this->name_.data(), path.data());
		ZONETOOL_INFO("Compiling took %llu msec.", (GetTickCount64() - start_time));
	}

	zone_interface::zone_interface(std::string name)
	{
		this->name_ = name;

		this->m_assetbase = 0;

		auto max_memory_size = max_zone_size;
		if (utils::flags::has_flag("more_memory"))
		{
			max_memory_size = max_memory_size * 2;
		}
		this->m_zonemem = std::make_shared<zone_memory>(max_memory_size);
	}

	zone_interface::~zone_interface()
	{
		// wipe all assets
		m_assets.clear();
	}
}

namespace zonetool::iw6::renames
{
	namespace
	{
		std::unordered_map<std::int32_t, std::unordered_map<std::string, std::string>> table;
		std::size_t hits = 0;
	}

	void clear()
	{
		table.clear();
		hits = 0;
	}

	bool any()
	{
		return !table.empty();
	}

	void load(const std::string& fastfile)
	{
		clear();
		const auto path = "zone_source\\" + fastfile + "_renames.csv";
		if (!std::filesystem::exists(path))
		{
			return;
		}
		auto parser = csv::parser(path.data(), ',');
		if (!parser.valid())
		{
			return;
		}
		auto rows = parser.get_rows();
		if (rows == nullptr)
		{
			return;
		}
		std::size_t n = 0;
		for (auto i = 0; i < parser.get_num_rows(); i++)
		{
			auto* row = rows[i];
			if (row == nullptr || row->fields == nullptr || row->num_fields < 3 || !strlen(row->fields[0]) ||
				row->fields[0][0] == '#' || (row->fields[0][0] == '/' && row->fields[0][1] == '/'))
			{
				continue;
			}
			const auto type = type_to_int(row->fields[0]);
			if (type < 0)
			{
				ZONETOOL_WARNING("renames: unknown asset type \"%s\" in %s", row->fields[0], path.data());
				continue;
			}
			table[type][row->fields[1]] = row->fields[2];
			n++;
		}
		ZONETOOL_INFO("renames: %zu asset names mapped from %s", n, path.data());
	}

	std::string apply(std::int32_t type, const std::string& name)
	{
		if (table.empty() || name.empty())
		{
			return name;
		}
		const auto it = table.find(type);
		if (it == table.end())
		{
			return name;
		}
		const bool ref = name[0] == ',';
		const auto bare = ref ? name.substr(1) : name;
		const auto jt = it->second.find(bare);
		if (jt == it->second.end())
		{
			return name;
		}
		hits++;
		return ref ? "," + jt->second : jt->second;
	}

}

namespace zonetool::iw6::default_assets
{
	namespace
	{
		std::vector<std::string> names;
	}

	void add(std::int32_t type, const std::string& name)
	{
		names.push_back(std::string(type_to_string(XAssetType(type))) + ":" + name);
	}

	void clear()
	{
		names.clear();
	}

	void report()
	{
		if (names.empty())
		{
			return;
		}

		constexpr std::size_t max_listed = 20;
		std::string list;
		for (std::size_t i = 0; i < names.size() && i < max_listed; i++)
		{
			list += (i ? "," : "") + names[i];
		}
		if (names.size() > max_listed)
		{
			list += ",...";
		}

		ZONETOOL_WARNING("%zu assets fell back to engine defaults: %s", names.size(), list.data());
	}
}
