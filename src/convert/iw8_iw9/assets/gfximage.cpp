#include <std_include.hpp>

#include "../include.hpp"
#include "gfximage.hpp"
#include "material.hpp"

#include <DirectXTex.h>

#include <utils/flags.hpp>

namespace zonetool::iw8::converter::iw9::gfximage
{
	namespace
	{
		std::unordered_set<std::string> dumped_images;
		std::unordered_map<std::string, std::array<unsigned char, 4>> average_colors;

		std::optional<unsigned int> convert_map_type(const GfxImageFlags flags)
		{
			switch (flags & IMG_DISK_FLAG_MAPTYPE_MASK)
			{
			case IMG_DISK_FLAG_MAPTYPE_2D: return zonetool::iw9::IMG_FLAG_MAPTYPE_2D;
			case IMG_DISK_FLAG_MAPTYPE_1D: return zonetool::iw9::IMG_FLAG_MAPTYPE_1D;
			case IMG_DISK_FLAG_MAPTYPE_3D: return zonetool::iw9::IMG_FLAG_MAPTYPE_3D;
			case IMG_DISK_FLAG_MAPTYPE_CUBE: return zonetool::iw9::IMG_FLAG_MAPTYPE_CUBE;
			case IMG_DISK_FLAG_MAPTYPE_ARRAY: return zonetool::iw9::IMG_FLAG_MAPTYPE_ARRAY;
			case IMG_DISK_FLAG_MAPTYPE_CUBE_ARRAY: return zonetool::iw9::IMG_FLAG_MAPTYPE_CUBE_ARRAY;
			default: return {};
			}
		}

		zonetool::iw9::GfxImageFlags convert_flags_with_map_type(const GfxImageFlags flags, const unsigned int map_type)
		{
			auto result = map_type;
			if (flags & IMG_DISK_FLAG_NOPICMIP)
			{
				result |= zonetool::iw9::IMG_FLAG_NOPICMIP;
			}

			if (flags & IMG_DISK_FLAG_NOMIPMAPS)
			{
				result |= zonetool::iw9::IMG_FLAG_NOMIPMAPS;
			}

			if (flags & IMG_DISK_FLAG_GAMMA_SRGB)
			{
				result |= zonetool::iw9::IMG_FLAG_GAMMA_SRGB;
			}

			if (flags & IMG_DISK_FLAG_PACKED_ATLAS)
			{
				result |= zonetool::iw9::IMG_FLAG_PACKED_ATLAS;
			}

			return static_cast<zonetool::iw9::GfxImageFlags>(result);
		}

		zonetool::iw9::XHash image_name(const std::string_view name)
		{
			return name.find('*') != std::string_view::npos ? zonetool::iw9::xhash(name) : zonetool::iw9::xhash_named(name);
		}

		std::size_t get_max_image_size()
		{
			return std::stoull(utils::flags::get_flag("max_image_size").value_or("0"));
		}

		std::uint32_t get_first_level(const GfxImage* asset)
		{
			const auto max_size = get_max_image_size();
			if (!max_size)
			{
				return 0;
			}

			auto level = 0u;
			while (level + 1 < asset->levelCount && std::max<std::size_t>(asset->width >> level, asset->height >> level) > max_size)
			{
				level++;
			}

			return level;
		}

		std::optional<std::string> drop_levels(const GfxImage* asset, const std::string_view pixels, const std::uint32_t first_level)
		{
			const auto format = get_dxgi_format(asset->format);
			const auto is_3d = (asset->flags & IMG_DISK_FLAG_MAPTYPE_MASK) == IMG_DISK_FLAG_MAPTYPE_3D;

			std::string result;
			std::size_t offset{};
			for (auto item = 0u; item < get_image_item_count(asset); item++)
			{
				for (auto level = 0u; level < std::max<std::uint32_t>(1, asset->levelCount); level++)
				{
					std::size_t row_pitch{};
					std::size_t slice_pitch{};
					if (FAILED(DirectX::ComputePitch(format, std::max(1, asset->width >> level), std::max(1, asset->height >> level), row_pitch, slice_pitch)))
					{
						return {};
					}

					const auto size = slice_pitch * (is_3d ? std::max(1, asset->depth >> level) : 1);
					const auto padded_size = (size + 15) & ~static_cast<std::size_t>(15);
					if (offset + padded_size > pixels.size())
					{
						return {};
					}

					if (level >= first_level)
					{
						result.append(pixels.substr(offset, padded_size));
					}

					offset += padded_size;
				}
			}

			if (offset != pixels.size())
			{
				return {};
			}

			return result;
		}

		std::optional<DirectX::Image> get_average_level(const GfxImage* asset, const std::string_view pixels)
		{
			DirectX::Image image{};
			image.format = get_dxgi_format(asset->format);

			std::size_t offset{};
			for (auto level = 0u; level < std::max<std::uint32_t>(1, asset->levelCount); level++)
			{
				image.width = std::max(1, asset->width >> level);
				image.height = std::max(1, asset->height >> level);
				if (FAILED(DirectX::ComputePitch(image.format, image.width, image.height, image.rowPitch, image.slicePitch))
					|| offset + image.slicePitch > pixels.size())
				{
					return {};
				}

				image.pixels = reinterpret_cast<std::uint8_t*>(const_cast<char*>(pixels.data())) + offset;
				offset += (image.slicePitch + 15) & ~static_cast<std::size_t>(15);
				if (image.width <= 1024 && image.height <= 1024)
				{
					break;
				}
			}

			return image;
		}

		void store_average_color(const GfxImage* asset, const std::string_view pixels)
		{
			if ((asset->flags & IMG_DISK_FLAG_MAPTYPE_MASK) != IMG_DISK_FLAG_MAPTYPE_2D)
			{
				return;
			}

			const auto level = get_average_level(asset, pixels);
			if (!level)
			{
				return;
			}

			const auto format = DirectX::IsSRGB(level->format) ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
			DirectX::ScratchImage decoded;
			if (level->format != format)
			{
				const auto result = DirectX::IsCompressed(level->format)
					? DirectX::Decompress(*level, format, decoded)
					: DirectX::Convert(*level, format, DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, decoded);
				if (FAILED(result))
				{
					return;
				}
			}

			const auto& image = decoded.GetImageCount() ? *decoded.GetImage(0, 0, 0) : *level;
			std::array<std::size_t, 4> sums{};
			for (std::size_t row = 0; row < image.height; row++)
			{
				for (std::size_t column = 0; column < image.width; column++)
				{
					for (std::size_t channel = 0; channel < 4; channel++)
					{
						sums[channel] += image.pixels[row * image.rowPitch + column * 4 + channel];
					}
				}
			}

			auto& average = average_colors[asset->name];
			for (std::size_t channel = 0; channel < 4; channel++)
			{
				average[channel] = static_cast<unsigned char>(sums[channel] / (image.width * image.height));
			}
		}
	}

	std::optional<std::array<unsigned char, 4>> get_average_color(const GfxImage* asset)
	{
		const auto average = average_colors.find(asset->name);
		return average != average_colors.end() ? average->second : std::optional<std::array<unsigned char, 4>>{};
	}

	std::optional<unsigned char> convert_format(const GfxPixelFormat format)
	{
		switch (format)
		{
		case GFX_PF_R8: return zonetool::iw9::GFX_PF_R8;
		case GFX_PF_A8: return zonetool::iw9::GFX_PF_A8;
		case GFX_PF_L8: return zonetool::iw9::GFX_PF_L8;
		case GFX_PF_R8G8: return zonetool::iw9::GFX_PF_R8G8;
		case GFX_PF_L8A8: return zonetool::iw9::GFX_PF_L8A8;
		case GFX_PF_R8G8B8A8: return zonetool::iw9::GFX_PF_R8G8B8A8;
		case GFX_PF_R8G8B8A8_SRGB: return zonetool::iw9::GFX_PF_R8G8B8A8_SRGB;
		case GFX_PF_R8_SNORM: return zonetool::iw9::GFX_PF_R8_SNORM;
		case GFX_PF_R8G8_SNORM: return zonetool::iw9::GFX_PF_R8G8_SNORM;
		case GFX_PF_R16: return zonetool::iw9::GFX_PF_R16;
		case GFX_PF_R16G16: return zonetool::iw9::GFX_PF_R16G16;
		case GFX_PF_R16G16B16A16: return zonetool::iw9::GFX_PF_R16G16B16A16;
		case GFX_PF_R16_SNORM: return zonetool::iw9::GFX_PF_R16_SNORM;
		case GFX_PF_R16F: return zonetool::iw9::GFX_PF_R16F;
		case GFX_PF_R16G16F: return zonetool::iw9::GFX_PF_R16G16F;
		case GFX_PF_R16G16B16A16F: return zonetool::iw9::GFX_PF_R16G16B16A16F;
		case GFX_PF_R32F: return zonetool::iw9::GFX_PF_R32F;
		case GFX_PF_R32G32F: return zonetool::iw9::GFX_PF_R32G32F;
		case GFX_PF_R32G32B32A32F: return zonetool::iw9::GFX_PF_R32G32B32A32F;
		case GFX_PF_D16: return zonetool::iw9::GFX_PF_D16;
		case GFX_PF_D32F: return zonetool::iw9::GFX_PF_D32F;
		case GFX_PF_D32F_S8: return zonetool::iw9::GFX_PF_D32F_S8;
		case GFX_PF_R8_UINT: return zonetool::iw9::GFX_PF_R8_UINT;
		case GFX_PF_R16_UINT: return zonetool::iw9::GFX_PF_R16_UINT;
		case GFX_PF_R32_UINT: return zonetool::iw9::GFX_PF_R32_UINT;
		case GFX_PF_R32G32_UINT: return zonetool::iw9::GFX_PF_R32G32_UINT;
		case GFX_PF_R32G32B32A32_UINT: return zonetool::iw9::GFX_PF_R32G32B32A32_UINT;
		case GFX_PF_R10G10B10A2_UINT: return zonetool::iw9::GFX_PF_R10G10B10A2_UINT;
		case GFX_PF_R5G6B5: return zonetool::iw9::GFX_PF_R5G6B5;
		case GFX_PF_R10G10B10A2: return zonetool::iw9::GFX_PF_R10G10B10A2;
		case GFX_PF_R9G9B9E5_SHAREDEXP: return zonetool::iw9::GFX_PF_R9G9B9E5_SHAREDEXP;
		case GFX_PF_R11G11B10F: return zonetool::iw9::GFX_PF_R11G11B10F;
		case GFX_PF_BC1: return zonetool::iw9::GFX_PF_BC1;
		case GFX_PF_BC1_SRGB: return zonetool::iw9::GFX_PF_BC1_SRGB;
		case GFX_PF_BC2: return zonetool::iw9::GFX_PF_BC2;
		case GFX_PF_BC2_SRGB: return zonetool::iw9::GFX_PF_BC2_SRGB;
		case GFX_PF_BC3: return zonetool::iw9::GFX_PF_BC3;
		case GFX_PF_BC3_SRGB: return zonetool::iw9::GFX_PF_BC3_SRGB;
		case GFX_PF_BC4: return zonetool::iw9::GFX_PF_BC4;
		case GFX_PF_BC5: return zonetool::iw9::GFX_PF_BC5;
		case GFX_PF_BC5S: return zonetool::iw9::GFX_PF_BC5S;
		case GFX_PF_BC6H: return zonetool::iw9::GFX_PF_BC6H;
		case GFX_PF_BC6HS: return zonetool::iw9::GFX_PF_BC6HS;
		case GFX_PF_BC7: return zonetool::iw9::GFX_PF_BC7;
		case GFX_PF_BC7_SRGB: return zonetool::iw9::GFX_PF_BC7_SRGB;
		case GFX_PF_R8G8B8A8_SNORM: return zonetool::iw9::GFX_PF_R8G8B8A8_SNORM;
		default: return {};
		}
	}

	std::optional<zonetool::iw9::GfxImageFlags> convert_flags(const GfxImageFlags flags)
	{
		const auto map_type = convert_map_type(flags);
		if (!map_type)
		{
			return {};
		}

		return convert_flags_with_map_type(flags, *map_type);
	}

	zonetool::iw9::GfxImage* convert(const GfxImage* asset, utils::memory::allocator& allocator)
	{
		const auto format = convert_format(asset->format);
		if (!format)
		{
			ZONETOOL_WARNING("Image \"%s\" has the format %d, IW9 has no equivalent", asset->name, asset->format);
			return nullptr;
		}

		const auto map_type = convert_map_type(asset->flags);
		if (!map_type)
		{
			ZONETOOL_WARNING("Image \"%s\" has the map type 0x%X, IW9 has no equivalent", asset->name, asset->flags & IMG_DISK_FLAG_MAPTYPE_MASK);
			return nullptr;
		}

		auto pixels = get_image_pixels(asset);
		if (!pixels)
		{
			ZONETOOL_WARNING("Cannot read the pixels of image \"%s\"", asset->name);
			return nullptr;
		}

		store_average_color(asset, *pixels);

		auto first_level = get_first_level(asset);
		if (first_level)
		{
			if (auto trimmed = drop_levels(asset, *pixels, first_level))
			{
				pixels = std::move(trimmed);
			}
			else
			{
				ZONETOOL_WARNING("Cannot reduce the size of image \"%s\"", asset->name);
				first_level = 0;
			}
		}

		const auto is_3d = *map_type == zonetool::iw9::IMG_FLAG_MAPTYPE_3D;

		const auto result = allocator.allocate<zonetool::iw9::GfxImage>();
		result->name = image_name(asset->name);
		result->flags = convert_flags_with_map_type(asset->flags, *map_type);
		result->totalSize = static_cast<unsigned int>(pixels->size());
		result->unknown1C = asset->semanticSpecific.maxMipMap;
		result->width = static_cast<unsigned short>(std::max(1, asset->width >> first_level));
		result->height = static_cast<unsigned short>(std::max(1, asset->height >> first_level));
		result->depth = static_cast<unsigned short>(is_3d ? std::max(1, asset->depth >> first_level) : asset->depth);
		result->numElements = asset->numElements;
		result->format = *format;
		result->unknown2B = static_cast<char>((asset->semantic & 0xF) | (asset->category << 4));
		result->levelCount = static_cast<unsigned char>(std::max<std::uint32_t>(1, asset->levelCount) - first_level);
		result->unknown2D = static_cast<char>(asset->unknown);

		if (asset->flags & IMG_DISK_FLAG_PACKED_ATLAS)
		{
			result->packedAtlasDataSize = asset->atlasInfo.packedAtlasDataSize;
			result->packedAtlasData = allocator.allocate_array<char>(asset->atlasInfo.packedAtlasDataSize);
			std::memcpy(result->packedAtlasData, asset->packedAtlasData, asset->atlasInfo.packedAtlasDataSize);
		}
		else
		{
			std::memcpy(&result->packedAtlasDataSize, &asset->atlasInfo, sizeof(result->packedAtlasDataSize));
		}

		result->pixels.residentData = allocator.allocate_array<char>(pixels->size());
		std::memcpy(result->pixels.residentData, pixels->data(), pixels->size());
		return result;
	}

	void dump(GfxImage* asset)
	{
		if (!dumped_images.emplace(asset->name).second)
		{
			return;
		}

		utils::memory::allocator allocator;
		if (const auto converted = convert(asset, allocator))
		{
			zonetool::iw9::gfx_image::dump(converted);
			add_csv_row("image", zonetool::iw9::xhash_name(converted->name));
			if (std::string_view(asset->name).starts_with("compass_map_"))
			{
				material::dump_compass_material(asset);
			}
		}
	}
}
