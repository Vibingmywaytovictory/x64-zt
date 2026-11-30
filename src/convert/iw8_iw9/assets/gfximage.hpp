#pragma once

namespace zonetool::iw8::converter::iw9::gfximage
{
	std::optional<unsigned char> convert_format(GfxPixelFormat format);
	std::optional<zonetool::iw9::GfxImageFlags> convert_flags(GfxImageFlags flags);
	zonetool::iw9::GfxImage* convert(const GfxImage* asset, utils::memory::allocator& allocator);
	void dump(GfxImage* asset);
	void dump_octahedron_sky(GfxImage* asset);
	std::optional<std::array<unsigned char, 4>> get_average_color(const GfxImage* asset);
}
