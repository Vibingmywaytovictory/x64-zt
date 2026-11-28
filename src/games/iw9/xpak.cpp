#include <std_include.hpp>
#include "xpak.hpp"
#include "structs.hpp"

#include <io/game_files.hpp>
#include <log.hpp>
#include <xfile/oodle.hpp>

namespace zonetool::iw9::xpak
{
	namespace
	{
		struct entry_location
		{
			std::string xsub;
			std::uint64_t offset;
			std::size_t stored_size;
			std::size_t size;
			bool compressed;
		};

		std::unordered_map<std::uint64_t, entry_location> load_index()
		{
			const auto& files = game_files::get();

			std::unordered_map<std::uint64_t, entry_location> index;
			for (const auto& pak : files.list(".xpak"))
			{
				XPakFileHeader header{};
				if (!files.read(pak, 0, sizeof(header), &header) || header.magic != 'IPAK' || header.type != XPAK_FILE_LOCAL || !header.index.count)
				{
					continue;
				}

				std::vector<XPakIndexEntry> entries(header.index.count);
				if (header.index.size != entries.size() * sizeof(XPakIndexEntry)
					|| !files.read(pak, header.index.offset, entries.size() * sizeof(XPakIndexEntry), entries.data()))
				{
					ZONETOOL_ERROR("Cannot read the index of \"%s\"", pak.data());
					continue;
				}

				const auto base = pak.substr(0, pak.size() - std::strlen(".xpak"));
				const auto offset_bits = 32 - header.xsubIndexBits;
				for (const auto& entry : entries)
				{
					if (!entry.location)
					{
						continue;
					}

					const auto xsub = entry.location >> offset_bits;
					const auto offset = static_cast<std::uint64_t>(entry.location & ((1u << offset_bits) - 1)) << 7;
					index.try_emplace(entry.key, entry_location{std::format("{}-{:05}.xsub", base, xsub), offset, entry.storedSize, entry.size,
						entry.compressed != 0});
				}
			}

			ZONETOOL_INFO("Loaded %zu xpak entries", index.size());
			return index;
		}

		const std::unordered_map<std::uint64_t, entry_location>& get_index()
		{
			static const auto index = load_index();
			return index;
		}

		void decompress_record(const std::uint64_t key, const std::string& data, std::string& output)
		{
			if (data.size() < sizeof(XSubRecordHeader))
			{
				throw std::runtime_error("xsub record is too small");
			}

			const auto header = reinterpret_cast<const XSubRecordHeader*>(data.data());
			if (header->magic != 0xF01D || header->key != key)
			{
				throw std::runtime_error("xsub record has a bad header");
			}

			const auto blocks = reinterpret_cast<const XSubBlock*>(data.data() + sizeof(XSubRecordHeader));
			if (sizeof(XSubRecordHeader) + header->blockCount * sizeof(XSubBlock) > data.size())
			{
				throw std::runtime_error("xsub record blocks are out of bounds");
			}

			for (auto i = 0u; i < header->blockCount; i++)
			{
				const auto& block = blocks[i];
				if (block.type != XSUB_BLOCK_OODLE)
				{
					throw std::runtime_error(std::format("unsupported xsub block type {}", static_cast<int>(block.type)));
				}

				if (static_cast<std::size_t>(block.dataOffset) + block.compressedSize > data.size()
					|| static_cast<std::size_t>(block.outputOffset) + block.size > output.size())
				{
					throw std::runtime_error("xsub block is out of bounds");
				}

				xfile::oodle::decompress(std::string_view(data.data() + block.dataOffset, block.compressedSize), output.data() + block.outputOffset,
					block.size);
			}
		}
	}

	std::optional<std::string> read(const std::uint64_t key)
	{
		const auto& index = get_index();
		const auto location = index.find(key);
		if (location == index.end())
		{
			return {};
		}

		const auto& entry = location->second;
		std::string data(entry.stored_size, '\0');
		if (!game_files::get().read(entry.xsub, entry.offset, data.size(), data.data()))
		{
			return {};
		}

		if (!entry.compressed)
		{
			data.resize(std::min(data.size(), entry.size));
			return data;
		}

		std::string output(entry.size, '\0');
		decompress_record(key, data, output);
		return output;
	}
}
