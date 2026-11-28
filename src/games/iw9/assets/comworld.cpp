#include <std_include.hpp>
#include "comworld.hpp"

namespace zonetool::iw9
{
	namespace
	{
		template <typename Walk>
		void walk_primary_lights(Walk& walk, ComPrimaryLight*& field, const unsigned int count)
		{
			if (const auto lights = walk.array(field, count, 7))
			{
				for (auto i = 0u; i < count; i++)
				{
					walk.asset(ASSET_TYPE_LIGHT_DEF, lights[i].def);
				}
			}
		}

		template <typename Walk>
		void walk_unknown70(Walk& walk, ComWorldUnknown70& data)
		{
			walk.array(data.unknown10, data.count, 3);
			walk.array(data.unknown18, data.count, 3);
			walk.array(data.unknown20, data.count, 1);
			walk.array(data.unknown28, data.count, 1);
			walk.array(data.unknown30, data.count, 3);
			walk.array(data.unknown38, data.count, 3);
			walk.array(data.unknown40, data.count, 3);
			walk.array(data.unknown48, data.count, 1);
			walk.array(data.unknown50, data.count, 1);
			walk.array(data.unknown58, data.count, 3);
			walk.array(data.unknown60, data.unknown60Count, 1);
			walk.array(data.unknown68, data.unknown68Count, 7);
		}

		template <typename Walk>
		void walk_com_world(Walk walk, ComWorld& asset)
		{
			walk_snd_asset_data(walk, asset.unknown30);
			walk_snd_stream_assets(walk, asset.unknown40);
			walk_primary_lights(walk, asset.primaryLights, asset.primaryLightCount);
			if (const auto unknown = walk.array(asset.unknown78, asset.primaryLightCount, 7))
			{
				for (auto i = 0u; i < asset.primaryLightCount; i++)
				{
					walk.array(unknown[i].unknown8, unknown[i].unknown8Count, 3);
					walk.array(unknown[i].unknown10, unknown[i].unknown10Count, 0);
					walk.array(unknown[i].unknown18, unknown[i].unknown18Count, 3);
				}
			}

			walk_unknown70(walk, asset.unknown80);
			walk_primary_lights(walk, asset.unknownF0, asset.primaryLightCount);
			walk.array(asset.unknownF8, asset.primaryLightCount, 1);
			walk.array(asset.unknown110, (asset.unknown68BitCount + 31) >> 5, 3);
			walk.array(asset.transientTable, asset.transientTableSize, 1);
			walk.string(asset.changeListInfo.userName);
			walk.string(asset.unknown148);
			walk.array(asset.unknown150.unknown8, asset.unknown150.count, 3);
			walk.array(asset.unknown150.unknown10, asset.unknown150.count, 1);
			if (const auto names = walk.array(asset.umbraGateNames, asset.numUmbraGates, 7))
			{
				for (auto i = 0u; i < asset.numUmbraGates; i++)
				{
					walk.string(names[i]);
				}
			}
		}

		template <typename Walk>
		void walk_vhm_data(Walk walk, VHMData& asset)
		{
			if (const auto layers = walk.array(asset.layers, asset.layerCount, 7))
			{
				for (auto i = 0u; i < asset.layerCount; i++)
				{
					auto& layer = layers[i];
					if (const auto tiles = walk.array(layer.tiles, layer.tileCount, 7))
					{
						for (auto j = 0u; j < layer.tileCount; j++)
						{
							const auto count = tiles[j].size * tiles[j].size;
							if (const auto data = walk.array(tiles[j].data, count, 7))
							{
								for (auto k = 0u; k < count; k++)
								{
									walk_snd_asset_data(walk, data[k]);
								}
							}
						}
					}

					walk.array(layer.unknown28, layer.unknown28Count, 1);
					walk.array(layer.unknown30, layer.unknown28Count, 1);
				}
			}
		}
	}

	void com_world::read(zone_reader& reader, ComWorld* asset)
	{
		reader.push_stream(XFILE_BLOCK_VIRTUAL);
		walk_com_world(read_walk{reader}, *asset);
		reader.pop_stream();
	}

	void com_world::write(zone_base* zone, zone_buffer* buf)
	{
		auto* data = this->asset_;
		auto* dest = buf->write(data);

		buf->push_stream(XFILE_BLOCK_VIRTUAL);
		walk_com_world(write_walk{zone, buf}, *dest);
		buf->pop_stream();
	}

	void com_world::dump(ComWorld* asset)
	{
		assetmanager::dumper dump;
		if (!dump.open("comworld\\"s + asset_file_name(xhash_name(asset->name)) + ".comworldb"))
		{
			return;
		}

		dump.dump_single(asset);
		walk_com_world(dump_walk{dump}, *asset);
		dump.close();
	}

	ComWorld* com_world::parse(const std::string& name, zone_memory* mem)
	{
		assetmanager::reader read(mem);
		if (!read.open("comworld\\"s + asset_file_name(name) + ".comworldb"))
		{
			return nullptr;
		}

		ZONETOOL_INFO("Parsing comworld \"%s\"...", name.data());

		auto* asset = read.read_single<ComWorld>();
		asset->name = parsed_asset_hash(asset->name, name);
		walk_com_world(parse_walk{read, mem}, *asset);
		read.close();
		return asset;
	}

	void com_world::init(const std::string& name, zone_memory* mem)
	{
		this->name_ = name;

		if (this->referenced())
		{
			this->asset_ = mem->allocate<ComWorld>();
			this->asset_->name = xhash_reference(name.substr(1));
			return;
		}

		this->asset_ = this->parse(name, mem);
	}

	void com_world::load_depending(zone_base* zone)
	{
		if (!this->referenced())
		{
			walk_com_world(depend_walk{zone}, *this->asset_);
		}
	}

	std::string com_world::name()
	{
		return this->name_;
	}

	std::int32_t com_world::type()
	{
		return ASSET_TYPE_COMWORLD;
	}

	void vhm_data::read(zone_reader& reader, VHMData* asset)
	{
		reader.push_stream(XFILE_BLOCK_VIRTUAL);
		walk_vhm_data(read_walk{reader}, *asset);
		reader.pop_stream();
	}

	void vhm_data::write(zone_base* zone, zone_buffer* buf)
	{
		auto* data = this->asset_;
		auto* dest = buf->write(data);

		buf->push_stream(XFILE_BLOCK_VIRTUAL);
		walk_vhm_data(write_walk{zone, buf}, *dest);
		buf->pop_stream();
	}

	void vhm_data::dump(VHMData* asset)
	{
		assetmanager::dumper dump;
		if (!dump.open("vhmdata\\"s + asset_file_name(xhash_name(asset->name)) + ".vhmdatab"))
		{
			return;
		}

		dump.dump_single(asset);
		walk_vhm_data(dump_walk{dump}, *asset);
		dump.close();
	}

	VHMData* vhm_data::parse(const std::string& name, zone_memory* mem)
	{
		assetmanager::reader read(mem);
		if (!read.open("vhmdata\\"s + asset_file_name(name) + ".vhmdatab"))
		{
			return nullptr;
		}

		ZONETOOL_INFO("Parsing vhmdata \"%s\"...", name.data());

		auto* asset = read.read_single<VHMData>();
		asset->name = parsed_asset_hash(asset->name, name);
		walk_vhm_data(parse_walk{read, mem}, *asset);
		read.close();
		return asset;
	}

	void vhm_data::init(const std::string& name, zone_memory* mem)
	{
		this->name_ = name;

		if (this->referenced())
		{
			this->asset_ = mem->allocate<VHMData>();
			this->asset_->name = xhash_reference(name.substr(1));
			return;
		}

		this->asset_ = this->parse(name, mem);
	}

	void vhm_data::load_depending(zone_base* zone)
	{
		if (!this->referenced())
		{
			walk_vhm_data(depend_walk{zone}, *this->asset_);
		}
	}

	std::string vhm_data::name()
	{
		return this->name_;
	}

	std::int32_t vhm_data::type()
	{
		return ASSET_TYPE_VHMDATA;
	}
}
