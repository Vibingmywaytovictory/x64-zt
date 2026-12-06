#pragma once

#include "../zonetool.hpp"
#include "compression.hpp"

#include <io/output_cache.hpp>

#include <utils/string.hpp>
#include <utils/flags.hpp>
#include <utils/io.hpp>
#include <utils/cryptography.hpp>

#include <chrono>

namespace zonetool::imagefile
{
	struct reusable_streams_header
	{
		std::uint64_t inputs;
		std::uint64_t pak;
	};

	std::optional<std::vector<XStreamFile>> find_reusable_streams(const std::string& fastfile, const std::string& pak_path, std::uint64_t inputs);
	void save_reusable_streams(const std::string& fastfile, const std::string& pak_path, std::uint64_t inputs, const std::vector<XStreamFile>& streams);

	template <typename T>
	bool has_new_stream(const T* image, const int stream)
	{
		return !image->image_stream_files[stream] && image->image_stream_blocks_paths[stream].has_value();
	}

	template <typename T>
	bool has_memory_stream(const std::vector<T*>& images)
	{
		return std::ranges::any_of(images, [](const T* image)
		{
			return std::ranges::any_of(image->image_stream_blocks, [](const auto& block) { return block.has_value(); });
		});
	}

	template <typename T>
	std::uint64_t get_stream_inputs(const std::vector<T*>& images, const std::uint16_t index, const int ff_version, const bool iw6_pak)
	{
		fingerprint result;
		result.add_value(cache_revision::pak_streams).add_value(index).add_value(ff_version).add_value(iw6_pak);
		for (auto i = 0; i < 4; i++)
		{
			for (const auto& image : images)
			{
				result.add_value(has_new_stream(image, i));
				if (has_new_stream(image, i))
				{
					result.add_file_stamp(image->image_stream_blocks_paths[i].value());
				}
			}
		}

		return result.value();
	}

	template <typename T>
	bool reuse_streams(const std::vector<T*>& images, const std::vector<XStreamFile>& streams, zone_memory* mem)
	{
		std::size_t count{};
		for (auto i = 0; i < 4; i++)
		{
			count += std::ranges::count_if(images, [&](const T* image) { return has_new_stream(image, i); });
		}

		if (count != streams.size())
		{
			return false;
		}

		auto stream = streams.begin();
		for (auto i = 0; i < 4; i++)
		{
			for (const auto& image : images)
			{
				if (image->image_stream_files[i])
				{
					continue;
				}

				image->image_stream_files[i] = mem->allocate<XStreamFile>();
				if (image->image_stream_blocks_paths[i].has_value())
				{
					*image->image_stream_files[i] = *stream++;
				}
			}
		}

		return true;
	}

	// IW6 pak: header, AES-256-ECB block table (one record per zlib block), then the blocks (0x140328CC4)
	namespace iw6
	{
		inline constexpr unsigned char table_key[32] = { // tomcrypt schedule at .rdata 0x1409E4BD0
			'A', 'u', '8', '3', 'i', 'L', 'C', 'R', 'Y', 'q', 'i', 'X', 'o', '7', 'u', 'H',
			'g', 'X', 'N', 'A', 'M', 'x', 'L', 'f', 'h', 'N', 'n', 'i', 'n', 'd', 'S', 's'};

#pragma pack(push, 1)
		struct block_record
		{
			std::uint64_t offset;
			std::uint32_t adler32;
			std::uint32_t unused;
		};
#pragma pack(pop)
		static_assert(sizeof(block_record) == 16);
		static_assert(sizeof(XPakHeader) == 316);

		inline block_record make_record(const std::uint64_t offset, const std::string& zlib_block)
		{
			if (zlib_block.size() < 6 || static_cast<std::uint8_t>(zlib_block[0]) != 0x78)
			{
				ZONETOOL_FATAL("imagefile block at 0x%llX is not a zlib stream (%zu bytes)", offset, zlib_block.size());
			}

			const auto* trailer = reinterpret_cast<const std::uint8_t*>(zlib_block.data() + zlib_block.size() - 4);
			const auto adler32 = static_cast<std::uint32_t>(trailer[0]) << 24 | static_cast<std::uint32_t>(trailer[1]) << 16
				| static_cast<std::uint32_t>(trailer[2]) << 8 | static_cast<std::uint32_t>(trailer[3]);
			return {offset, adler32, 0};
		}

		inline void encrypt(const void* in, void* out, const std::size_t len)
		{
			auto cipher = find_cipher("aes");
			if (cipher < 0)
			{
				cipher = register_cipher(&aes_desc);
			}

			symmetric_ECB ecb{};
			if (cipher < 0 || len % 16 != 0 || len > ULONG_MAX
				|| ecb_start(cipher, table_key, static_cast<int>(sizeof(table_key)), 0, &ecb) != CRYPT_OK)
			{
				ZONETOOL_FATAL("imagefile: cannot set up AES-256-ECB for %zu bytes", len);
			}

			const auto result = ecb_encrypt(static_cast<const unsigned char*>(in), static_cast<unsigned char*>(out),
				static_cast<unsigned long>(len), &ecb);
			ecb_done(&ecb);

			if (result != CRYPT_OK)
			{
				ZONETOOL_FATAL("imagefile: AES-256-ECB failed (%d)", result);
			}
		}

		inline void write_table(std::string& buffer, const std::vector<block_record>& records)
		{
			const auto table_size = records.size() * sizeof(block_record);
			if (buffer.size() < sizeof(XPakHeader) + table_size)
			{
				ZONETOOL_FATAL("imagefile: no room for a %zu-record block table", records.size());
			}

			auto* header = reinterpret_cast<XPakHeader*>(buffer.data());

			std::uint8_t count_block[16]{};
			const auto count = static_cast<std::uint32_t>(records.size());
			std::memcpy(count_block, &count, sizeof(count));
			encrypt(count_block, header->unknown, sizeof(count_block));

			static constexpr std::uint8_t no_records = 0;
			const auto* plain = records.empty() ? &no_records : reinterpret_cast<const std::uint8_t*>(records.data());
			const auto hash = utils::cryptography::sha256::compute(plain, table_size, false);
			std::memcpy(header->hash.bytes, hash.data(), sizeof(header->hash.bytes));

			std::memset(header->signature.bytes, 0, sizeof(header->signature.bytes)); // the iw6-mod client accepts it

			if (!records.empty())
			{
				encrypt(records.data(), buffer.data() + sizeof(XPakHeader), table_size);
			}
		}
	}

	template <typename T>
	void compress_images(const std::vector<T*>& images, const bool zlib_blocks)
	{
		ZONETOOL_INFO("Compressing images...");

		const auto max_threads = utils::flags::get_thread_count() * 2;
		const auto images_per_thread = std::max(1, static_cast<int>(images.size() / max_threads));

		std::vector<std::thread> threads;

		const auto start_thread = [&](const int index, const int count)
		{
			threads.emplace_back([&, index, count]
			{
				for (auto i = index; i < index + count; i++)
				{
					const auto image = images[i];
					for (auto o = 0; o < 4; o++)
					{
						std::string block;
						if (zlib_blocks && image->image_stream_blocks[o].has_value())
						{
							block = std::move(image->image_stream_blocks[o].value());
						}
						else if (image->image_stream_blocks_paths[o].has_value())
						{
							block = utils::io::read_file(image->image_stream_blocks_paths[o].value());
						}
						else
						{
							continue;
						}

						if (zlib_blocks)
						{
							const auto compressed = compression::compress_zlib(
								reinterpret_cast<const std::uint8_t*>(block.data()), block.size());
							image->image_stream_blocks[o].emplace(reinterpret_cast<const char*>(compressed.data()), compressed.size());
						}
						else
						{
							image->image_stream_blocks[o].emplace(compression::lz4::compress_lz4_block(block));
						}
					}
				}
			});
		};

		auto images_left = static_cast<int>(images.size());
		auto index = 0;
		while (images_left > 0)
		{
			const auto count = std::min(images_left, images_per_thread);
			start_thread(index, count);
			index += count;
			images_left -= count;
		}

		for (auto& thread : threads)
		{
			if (thread.joinable())
			{
				thread.join();
			}
		}
	}

	template <typename T>
	void generate(const std::string& fastfile, std::uint16_t index, int ff_version, const std::string& ff_header,
		std::vector<T*> images, zone_memory* mem, const bool iw6_pak = false)
	{
		if (images.size() == 0)
		{
			return;
		}

		const auto start = std::chrono::steady_clock::now();

		const auto pak_path = filesystem::get_output_path() + fastfile + ".pak";
		const auto use_cache = !(iw6_pak && has_memory_stream(images));
		const auto inputs = get_stream_inputs(images, index, ff_version, iw6_pak);
		if (use_cache)
		{
			if (const auto streams = find_reusable_streams(fastfile, pak_path, inputs); streams && reuse_streams(images, *streams, mem))
			{
				ZONETOOL_INFO("Streamed images are unchanged, reusing \"%s\"", pak_path.data());
				return;
			}
		}

		compress_images(images, iw6_pak);

		std::size_t block_count = 0;
		std::size_t block_bytes = 0;
		if (iw6_pak)
		{
			for (auto i = 0; i < 4; i++)
			{
				for (const auto& image : images)
				{
					if (!image->image_stream_files[i] && image->image_stream_blocks[i].has_value())
					{
						block_count++;
						block_bytes += image->image_stream_blocks[i]->size();
					}
				}
			}
		}

		std::vector<XStreamFile> written_streams;
		std::string image_file_buffer;
		std::vector<iw6::block_record> records;

		ZONETOOL_INFO("Writing imagefile...");

		XPakHeader header{};
		std::memcpy(&header.header, ff_header.data(), ff_header.size());
		header.version = ff_version;

		image_file_buffer.append(reinterpret_cast<char*>(&header), sizeof(XPakHeader));

		if (iw6_pak)
		{
			const auto table_end = sizeof(XPakHeader) + block_count * sizeof(iw6::block_record);
			image_file_buffer.reserve(table_end + block_bytes);
			image_file_buffer.resize(table_end);
			records.reserve(block_count);
		}

		const auto write_image_file = [&]
		{
			if (iw6_pak)
			{
				if (records.size() != block_count)
				{
					ZONETOOL_FATAL("imagefile: wrote %zu blocks but reserved a table for %zu", records.size(), block_count);
				}

				iw6::write_table(image_file_buffer, records);
			}
			else
			{
				const auto header = reinterpret_cast<XPakHeader*>(image_file_buffer.data());

				const auto hash_start = reinterpret_cast<std::uint8_t*>(image_file_buffer.data() + sizeof(XPakHeader));
				const auto len = image_file_buffer.size() - sizeof(XPakHeader);

				const auto hash = utils::cryptography::sha256::compute(hash_start, len, false);
				std::memcpy(header->hash.bytes, hash.data(), sizeof(header->hash));
			}

			utils::io::write_file(pak_path, image_file_buffer);

			const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
			ZONETOOL_INFO("Wrote %s: %zu images, %zu bytes, %lld ms", pak_path.data(), images.size(),
				image_file_buffer.size(), static_cast<long long>(ms));
		};

		for (auto i = 0; i < 4; i++)
		{
			for (const auto& image : images)
			{
				if (image->image_stream_files[i])
				{
					continue;
				}

				image->image_stream_files[i] = mem->allocate<XStreamFile>();

				if (!image->image_stream_blocks[i].has_value())
				{
					continue;
				}

				const auto& data = image->image_stream_blocks[i].value();
				const auto offset = image_file_buffer.size();
				if (iw6_pak)
				{
					records.emplace_back(iw6::make_record(offset, data));
				}
				image_file_buffer.append(reinterpret_cast<const char*>(data.data()), data.size());
				const auto offset_end = image_file_buffer.size();
				image->image_stream_blocks[i].reset();

				image->image_stream_files[i]->fileIndex = index;
				image->image_stream_files[i]->offset = offset;
				image->image_stream_files[i]->offsetEnd = offset_end;
				written_streams.emplace_back(*image->image_stream_files[i]);
			}
		}

		write_image_file();
		if (use_cache)
		{
			save_reusable_streams(fastfile, pak_path, inputs, written_streams);
		}
	}
}
