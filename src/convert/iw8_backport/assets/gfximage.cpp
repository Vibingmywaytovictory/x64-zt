#include <std_include.hpp>
#include "../include.hpp"
#include "gfximage.hpp"

#include <utils/flags.hpp>

namespace zonetool::iw8::converter::backport::gfximage
{
	namespace
	{
		std::size_t get_max_image_size()
		{
			static const auto size = std::stoull(utils::flags::get_flag("max_image_size").value_or("0"));
			return size;
		}

		std::optional<int> get_resident_stream(const GfxImage* asset)
		{
			std::optional<int> result;
			for (auto i = 0; i < static_cast<int>(std::size(asset->streams)); i++)
			{
				const auto& stream = asset->streams[i];
				if (!stream.xpakEntry.key)
				{
					continue;
				}

				const auto max_size = get_max_image_size();
				if (!result || !max_size || std::max<std::size_t>(stream.width, stream.height) <= max_size)
				{
					result = i;
				}
			}

			return result;
		}

		std::optional<std::string> read_stream_pixels(const GfxImage* asset, const int stream)
		{
			std::string pixels;
			for (auto i = stream; i >= 0; i--)
			{
				if (!asset->streams[i].xpakEntry.key)
				{
					continue;
				}

				const auto part = get_image_stream_pixels(asset, i);
				if (!part)
				{
					return {};
				}

				pixels.append(*part);
			}

			if (pixels.size() != asset->streams[stream].pixelSize)
			{
				return {};
			}

			return pixels;
		}

		void make_resident(GfxImage* image, char* pixels, const unsigned int size, const unsigned short width, const unsigned short height,
			const unsigned char level_count)
		{
			image->flags = static_cast<GfxImageFlags>(image->flags & ~IMG_DISK_FLAG_STREAMED);
			image->totalSize = size;
			image->width = width;
			image->height = height;
			image->levelCount = level_count;
			image->streamedPartCount = 0;
			std::memset(image->streams, 0, sizeof(image->streams));
			image->fallback = nullptr;
			image->pixels.residentData = pixels;
		}
	}

	void dump(GfxImage* asset)
	{
		const auto map_type = asset->flags & IMG_DISK_FLAG_MAPTYPE_MASK;
		if (!(asset->flags & IMG_DISK_FLAG_STREAMED))
		{
			zonetool::iw8::gfx_image::dump(asset);
			return;
		}

		if (get_image_item_count(asset) != 1 || map_type == IMG_DISK_FLAG_MAPTYPE_3D)
		{
			ZONETOOL_WARNING("Image \"%s\" stays streamed, only 2D images become resident", asset->name);
			zonetool::iw8::gfx_image::dump(asset);
			return;
		}

		auto converted = *asset;
		std::optional<std::string> pixels;
		if (const auto stream = get_resident_stream(asset))
		{
			pixels = read_stream_pixels(asset, *stream);
			if (pixels)
			{
				const auto& data = asset->streams[*stream];
				make_resident(&converted, pixels->data(), data.pixelSize, data.width, data.height, static_cast<unsigned char>(data.levelCount));
			}
		}

		if (!pixels && asset->fallback && asset->fallback->pixels)
		{
			const auto& fallback = *asset->fallback;
			make_resident(&converted, fallback.pixels, fallback.size, fallback.width, fallback.height, 1);
			ZONETOOL_WARNING("Image \"%s\" has no streamed pixels, it uses its %ux%u fallback", asset->name, fallback.width, fallback.height);
		}
		else if (!pixels)
		{
			ZONETOOL_WARNING("Image \"%s\" has no streamed pixels and stays streamed", asset->name);
		}

		zonetool::iw8::gfx_image::dump(&converted);
	}
}
