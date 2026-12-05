#include <std_include.hpp>

#include "../include.hpp"
#include "gfximage.hpp"

#include <utils/io.hpp>
#include <utils/string.hpp>
#include <formats/compression.hpp>

#pragma warning( push )
#pragma warning( disable : 4459 )
#include <DirectXTex.h>
#pragma warning( pop )

#include <zlib.h>

namespace zonetool::h1
{
	namespace converter::iw7
	{
		namespace gfximage
		{
			namespace
			{
				std::string clean_name(const std::string& name)
				{
					auto new_name = name;

					for (auto i = 0u; i < name.size(); i++)
					{
						switch (new_name[i])
						{
						case '*':
							new_name[i] = '_';
							break;
						}
					}

					return new_name;
				}
			}

			zonetool::iw7::TextureSemantic convert(IMG_TS ts)
			{
				switch (ts)
				{
				case TS_2D:
					return zonetool::iw7::TS_2D;
					break;
				case TS_FUNCTION:
					return zonetool::iw7::TS_FUNCTION;
					break;
				case TS_COLOR_MAP:
					return zonetool::iw7::TS_COLOR_MAP;
					break;
				case TS_DETAIL_MAP:
					return zonetool::iw7::TS_DETAIL_MAP;
					break;
				case TS_NORMAL_MAP:
					return zonetool::iw7::TS_NORMAL_MAP;
					break;
				case TS_UNUSED_2:
				case TS_UNUSED_3:
				case TS_UNUSED_4:
				case TS_UNUSED_5:
					return zonetool::iw7::TS_UNUSED_4;
					break;
				case TS_SPECULAR_MAP:
					return zonetool::iw7::TS_SPECULAR_MAP;
					break;
				case TS_OCEANFLOW_DISPLACEMENT_MAP:
					return zonetool::iw7::TS_DISPLACEMENT_MAP;
				case TS_WATER_MAP:
					return zonetool::iw7::TS_UNUSED_10;
					break;
				case TS_OCEAN_DISPLACEMENT_MAP:
					return zonetool::iw7::TS_DISPLACEMENT_MAP;
					break;
				case TS_DISPLACEMENT_MAP:
					return zonetool::iw7::TS_DISPLACEMENT_MAP;
					break;
				case TS_PARALLAX_MAP:
					return zonetool::iw7::TS_PARALLAX_MAP;
					break;
				}

				return zonetool::iw7::TS_2D;
			}

			void decode_bc5_snorm_channel(const std::uint8_t* src, float* out)
			{
				const auto e0 = static_cast<int>(static_cast<std::int8_t>(src[0]));
				const auto e1 = static_cast<int>(static_cast<std::int8_t>(src[1]));
				float palette[8]{};
				palette[0] = std::max(-1.0f, static_cast<float>(e0) / 127.0f);
				palette[1] = std::max(-1.0f, static_cast<float>(e1) / 127.0f);
				if (e0 > e1)
				{
					for (int i = 1; i <= 6; i++)
					{
						palette[1 + i] = ((7 - i) * palette[0] + i * palette[1]) / 7.0f;
					}
				}
				else
				{
					for (int i = 1; i <= 4; i++)
					{
						palette[1 + i] = ((5 - i) * palette[0] + i * palette[1]) / 5.0f;
					}
					palette[6] = -1.0f;
					palette[7] = 1.0f;
				}

				std::uint64_t bits = 0;
				for (int i = 0; i < 6; i++)
				{
					bits |= static_cast<std::uint64_t>(src[2 + i]) << (8 * i);
				}
				for (int t = 0; t < 16; t++)
				{
					out[t] = palette[(bits >> (3 * t)) & 7];
				}
			}

			void encode_bc3_alpha_u8(const std::uint8_t vals[16], std::uint8_t* dst)
			{
				std::uint8_t a0 = 0;
				std::uint8_t a1 = 255;
				for (int t = 0; t < 16; t++)
				{
					a0 = std::max(a0, vals[t]);
					a1 = std::min(a1, vals[t]);
				}
				dst[0] = a0;
				dst[1] = a1;
				if (a0 == a1)
				{
					std::memset(dst + 2, 0, 6);
					return;
				}

				int palette[8]{};
				palette[0] = a0;
				palette[1] = a1;
				for (int i = 1; i <= 6; i++)
				{
					palette[1 + i] = ((7 - i) * a0 + i * a1 + 3) / 7;
				}

				std::uint64_t bits = 0;
				for (int t = 0; t < 16; t++)
				{
					int best_idx = 0;
					int best_err = 0x7FFFFFFF;
					for (int k = 0; k < 8; k++)
					{
						const int err = std::abs(static_cast<int>(vals[t]) - palette[k]);
						if (err < best_err)
						{
							best_err = err;
							best_idx = k;
						}
					}
					bits |= static_cast<std::uint64_t>(best_idx) << (3 * t);
				}
				for (int i = 0; i < 6; i++)
				{
					dst[2 + i] = static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFF);
				}
			}

			void encode_bc3_green_u8(const std::uint8_t vals[16], std::uint8_t* dst)
			{
				std::uint8_t max_g = 0;
				std::uint8_t min_g = 255;
				for (int t = 0; t < 16; t++)
				{
					max_g = std::max(max_g, vals[t]);
					min_g = std::min(min_g, vals[t]);
				}
				const std::uint16_t g0 = max_g >> 2;
				const std::uint16_t g1 = min_g >> 2;
				const std::uint16_t c0 = static_cast<std::uint16_t>(g0 << 5);
				const std::uint16_t c1 = static_cast<std::uint16_t>(g1 << 5);
				dst[0] = static_cast<std::uint8_t>(c0 & 0xFF);
				dst[1] = static_cast<std::uint8_t>((c0 >> 8) & 0xFF);
				dst[2] = static_cast<std::uint8_t>(c1 & 0xFF);
				dst[3] = static_cast<std::uint8_t>((c1 >> 8) & 0xFF);

				if (c0 == c1)
				{
					std::memset(dst + 4, 0, 4);
					return;
				}

				const int v0 = (g0 << 2) | (g0 >> 4);
				const int v1 = (g1 << 2) | (g1 >> 4);
				const int palette[4] = { v0, v1, (2 * v0 + v1 + 1) / 3, (v0 + 2 * v1 + 1) / 3 };

				std::uint32_t idx_bits = 0;
				for (int t = 0; t < 16; t++)
				{
					int best_idx = 0;
					int best_err = 0x7FFFFFFF;
					for (int k = 0; k < 4; k++)
					{
						const int err = std::abs(static_cast<int>(vals[t]) - palette[k]);
						if (err < best_err)
						{
							best_err = err;
							best_idx = k;
						}
					}
					idx_bits |= static_cast<std::uint32_t>(best_idx) << (2 * t);
				}
				std::memcpy(dst + 4, &idx_bits, 4);
			}

			void transcode_bc5_snorm_to_iw7_bc3_normal(std::uint8_t* data, const std::size_t byte_size)
			{
				const auto blocks = byte_size / 16;
				for (std::size_t b = 0; b < blocks; b++)
				{
					auto* blk = data + b * 16;
					float xs[16]{};
					float ys[16]{};
					decode_bc5_snorm_channel(blk, xs);
					decode_bc5_snorm_channel(blk + 8, ys);

					std::uint8_t g_u8[16]{};
					std::uint8_t a_u8[16]{};
					for (int t = 0; t < 16; t++)
					{
						const float nx = xs[t];
						const float ny = ys[t];
						const float nz = std::sqrt(std::max(0.0f, 1.0f - nx * nx - ny * ny));
						const float inv_l1 = 1.0f / std::max(std::fabs(nx) + std::fabs(ny) + nz, 1e-6f);
						g_u8[t] = static_cast<std::uint8_t>(std::clamp(((nx + ny) * inv_l1 * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
						a_u8[t] = static_cast<std::uint8_t>(std::clamp(((nx - ny) * inv_l1 * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
					}

					encode_bc3_alpha_u8(a_u8, blk);
					encode_bc3_green_u8(g_u8, blk + 8);
				}
			}

			void transcode_h1_bc3_spec_to_iw7_bc3_spec(std::uint8_t* data, const std::size_t byte_size)
			{
				const auto blocks = byte_size / 16;
				for (std::size_t b = 0; b < blocks; b++)
				{
					auto* blk = data + b * 16;
					const int a0 = blk[0];
					const int a1 = blk[1];
					int palette[8]{};
					palette[0] = a0;
					palette[1] = a1;
					if (a0 > a1)
					{
						for (int k = 1; k <= 6; k++)
						{
							palette[1 + k] = ((7 - k) * a0 + k * a1) / 7;
						}
					}
					else
					{
						for (int k = 1; k <= 4; k++)
						{
							palette[1 + k] = ((5 - k) * a0 + k * a1) / 5;
						}
						palette[6] = 0;
						palette[7] = 255;
					}

					std::uint64_t bits = 0;
					for (int i = 0; i < 6; i++)
					{
						bits |= static_cast<std::uint64_t>(blk[2 + i]) << (8 * i);
					}

					std::uint8_t out_a[16]{};
					for (int t = 0; t < 16; t++)
					{
						const float g = static_cast<float>(palette[(bits >> (3 * t)) & 7]) / 255.0f;
						const float inv = 1.0f - g;
						const float a_iw7 = 1.0f - inv * inv;
						out_a[t] = static_cast<std::uint8_t>(std::clamp(a_iw7 * 255.0f + 0.5f, 0.0f, 255.0f));
					}

					encode_bc3_alpha_u8(out_a, blk);
				}
			}

			zonetool::iw7::GfxImage* convert(GfxImage* asset, utils::memory::allocator& allocator)
			{
				auto* new_asset = allocator.allocate<zonetool::iw7::GfxImage>();
				REINTERPRET_CAST_SAFE(name);

				COPY_VALUE(imageFormat);
				new_asset->flags = 0;
				COPY_VALUE_CAST(mapType); // this should be the same up till the new value
				new_asset->semantic = convert((IMG_TS)asset->semantic);
				new_asset->category = zonetool::iw7::GfxImageCategory(asset->category > 4 ? asset->category + 1 : asset->category);
				COPY_VALUE_CAST(picmip);
				COPY_VALUE_CAST(cardMemory);
				COPY_VALUE(dataLen1);
				COPY_VALUE(dataLen2);
				COPY_VALUE(width);
				COPY_VALUE(height);
				COPY_VALUE(depth);
				COPY_VALUE(numElements);
				COPY_VALUE(levelCount);
				COPY_VALUE(streamed);
				new_asset->unknown1 = 0;
				REINTERPRET_CAST_SAFE(pixelData);
				COPY_ARR(streams);

				if (!asset->streamed && asset->levelCount <= 1)
				{
					new_asset->flags |= zonetool::iw7::IMG_DISK_FLAG_NOMIPMAPS;
				}
				switch (new_asset->mapType)
				{
				case zonetool::iw7::MAPTYPE_1D:
					new_asset->flags |= zonetool::iw7::IMG_DISK_FLAG_MAPTYPE_1D;
					break;
				case zonetool::iw7::MAPTYPE_3D:
					new_asset->flags |= zonetool::iw7::IMG_DISK_FLAG_MAPTYPE_3D;
					break;
				case zonetool::iw7::MAPTYPE_CUBE:
					new_asset->flags |= zonetool::iw7::IMG_DISK_FLAG_MAPTYPE_CUBE;
					break;
				case zonetool::iw7::MAPTYPE_ARRAY:
					new_asset->flags |= zonetool::iw7::IMG_DISK_FLAG_MAPTYPE_ARRAY;
					break;
				case zonetool::iw7::MAPTYPE_CUBE_ARRAY:
					new_asset->flags |= zonetool::iw7::IMG_DISK_FLAG_MAPTYPE_CUBE_ARRAY;
					break;
				default:
					break;
				}

				if (asset->imageFormat == DXGI_FORMAT_BC5_SNORM && new_asset->semantic == zonetool::iw7::TS_NORMAL_MAP)
				{
					new_asset->imageFormat = DXGI_FORMAT_BC3_UNORM;
					if (!asset->streamed && asset->pixelData && asset->dataLen1 > 0)
					{
						auto* copy = allocator.allocate_array<std::uint8_t>(asset->dataLen1);
						std::memcpy(copy, asset->pixelData, asset->dataLen1);
						transcode_bc5_snorm_to_iw7_bc3_normal(copy, asset->dataLen1);
						new_asset->pixelData = copy;
					}
				}
				else if (asset->imageFormat == DXGI_FORMAT_BC3_UNORM && new_asset->semantic == zonetool::iw7::TS_SPECULAR_MAP)
				{
					if (!asset->streamed && asset->pixelData && asset->dataLen1 > 0)
					{
						auto* copy = allocator.allocate_array<std::uint8_t>(asset->dataLen1);
						std::memcpy(copy, asset->pixelData, asset->dataLen1);
						transcode_h1_bc3_spec_to_iw7_bc3_spec(copy, asset->dataLen1);
						new_asset->pixelData = copy;
					}
				}

				return new_asset;
			}

			void dump_streamed_image(GfxImage* image)
			{
				const auto name = clean_name(image->name);

				try
				{
					for (auto i = 0u; i < 4; i++)
					{
						std::string parent_path = filesystem::get_dump_path() + "streamed_images\\";
						std::string raw_path = utils::string::va("%s%s_stream%i.pixels", parent_path.data(), name.data(), i);
						if(utils::io::file_exists(raw_path))
						{
							// already dumped this stream, skip it to speedup the process
							continue;
						}

						const auto stream_file = &get_image_stream_files(image)[i];

						const char* filename = nullptr;
						if (stream_file->fileIndex == 96)
						{
							const auto& fastfile = filesystem::get_fastfile();
							filename = utils::string::va("%s.pak", fastfile.data());
						}
						else
						{
							filename = utils::string::va("imagefile%d.pak", stream_file->fileIndex);
						}

						const auto folder = filesystem::get_zone_path(filename);

						const auto imagefile_path = utils::string::va("%s%s", folder.data(), filename);
						std::ifstream imagefile;
						imagefile.open(imagefile_path, std::ios::binary);

						if (!imagefile.is_open() || stream_file->offset == 0 || stream_file->offsetEnd == 0)
						{
							continue;
						}

						std::string buffer;
						const auto size = stream_file->offsetEnd - stream_file->offset;
						buffer.resize(size);
						imagefile.seekg(stream_file->offset);
						imagefile.read(buffer.data(), size);

						auto pixel_data = compression::lz4::decompress_lz4_block(buffer);
						const auto converted_semantic = convert((IMG_TS)image->semantic);
						if (image->imageFormat == DXGI_FORMAT_BC5_SNORM && converted_semantic == zonetool::iw7::TS_NORMAL_MAP)
						{
							transcode_bc5_snorm_to_iw7_bc3_normal(reinterpret_cast<std::uint8_t*>(pixel_data.data()), pixel_data.size());
						}
						else if (image->imageFormat == DXGI_FORMAT_BC3_UNORM && converted_semantic == zonetool::iw7::TS_SPECULAR_MAP)
						{
							transcode_h1_bc3_spec_to_iw7_bc3_spec(reinterpret_cast<std::uint8_t*>(pixel_data.data()), pixel_data.size());
						}
						utils::io::write_file(raw_path, pixel_data, false);

					}
				}
				catch (...)
				{
					ZONETOOL_ERROR("Failed to dump streamed image \"%s\"", image->name);
				}

				utils::memory::allocator allocator;
				auto* new_asset = convert(image, allocator);

				const auto path = "streamed_images\\"s + name + ".iw7Image"s;
				assetmanager::dumper write;
				if (!write.open(path))
				{
					return;
				}

				write.dump_single(new_asset);
				write.dump_string(new_asset->name);
				write.close();
			}

			void dump(GfxImage* asset)
			{
				if (asset->streamed)
				{
					dump_streamed_image(asset);
					return;
				}

				utils::memory::allocator allocator;
				auto* new_asset = convert(asset, allocator);

				auto path = "images\\"s + clean_name(new_asset->name) + ".iw7Image"s;
				assetmanager::dumper write;
				if (!write.open(path))
				{
					return;
				}

				write.dump_single(new_asset);
				write.dump_string(new_asset->name);

				if (new_asset->pixelData)
				{
					write.dump_array(new_asset->pixelData, new_asset->dataLen1);
				}

				write.close();
			}
		}
	}
}
