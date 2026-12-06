#pragma once

// MW3 (IW5) DXT5 normal map -> Ghosts (IW6) BC5_SNORM, header-only so it can also be
// built into an offline test (2026-09-27). The includer provides <DirectXTex.h>.
//
// Why: Ghosts pixel shaders sample the normal map as BC5_SNORM and use
//   binormal slope = 2 * R, tangent slope = 2 * G          (flat texel = 0, 0)
// while MW3 sampled DXT5 and decoded (ps_lm_sm_sun_fog_r0c0n0s0_sm3, `def c1`)
//   binormal slope = 4.0645161 * G - 2.0645161, tangent slope = 4.08 * A - 2.08.
// Passed through unchanged, a flat MW3 texel reads (0.5, 0.5) in Ghosts: slopes (1, 1),
// every normal-mapped surface tilted ~55 degrees along its UV frame. So each texel is
// decoded with MW3's constants and stored as slope / 2, through R32G32_FLOAT (float ->
// SNORM is a plain clamp in DirectXTex, UNORM -> SNORM would add a 2x-1 bias).
// BC3 and BC5 both take 16 bytes per 4x4 block, so sizes and the stream split stay.
//
// The work is cut into jobs of whole block rows so one image's large mips spread over
// every core: the caller runs convert() for all jobs of all images in parallel. Jobs
// cover disjoint byte ranges and convert in place.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace iwi::iw5_normal_map
{
	struct job
	{
		std::uint8_t* blocks;     // first block row of the job, in place
		unsigned int width;       // level width in pixels
		unsigned int height;      // pixel rows covered by this job
		std::size_t row_pitch;    // bytes per block row
		unsigned int block_rows;
	};

	inline float clamp_unit(const float v)
	{
		return std::min(1.0f, std::max(-1.0f, v));
	}

	// the MW3 decode, halved: what the BC5_SNORM texel must hold (r = binormal, g = tangent)
	inline float bc5_r_from_dxt5(const float g)
	{
		return clamp_unit((g * 4.0645161f - 2.0645161f) * 0.5f);
	}

	inline float bc5_g_from_dxt5(const float a)
	{
		return clamp_unit((a * 4.08f - 2.08f) * 0.5f);
	}

	// Splits a BC3 image (levels largest first, repeated per face/element) into jobs.
	// Returns false when data_len does not match that layout; nothing is queued then.
	inline bool plan(std::uint8_t* pixels, const std::size_t data_len, const unsigned int width, const unsigned int height,
		const unsigned int levels, const unsigned int items, std::vector<job>& jobs,
		const std::size_t max_blocks_per_job = 16384)
	{
		std::vector<job> planned;
		std::size_t offset = 0;
		for (unsigned int item = 0; item < std::max(1u, items); item++)
		{
			for (unsigned int level = 0; level < std::max(1u, levels); level++)
			{
				const unsigned int w = std::max(1u, width >> level);
				const unsigned int h = std::max(1u, height >> level);
				const std::size_t blocks_x = (w + 3) / 4;
				const unsigned int blocks_y = (h + 3) / 4;
				const std::size_t row_pitch = blocks_x * 16;

				const auto rows_per_job = static_cast<unsigned int>(std::max<std::size_t>(1, max_blocks_per_job / blocks_x));
				for (unsigned int row = 0; row < blocks_y; row += rows_per_job)
				{
					const unsigned int rows = std::min(rows_per_job, blocks_y - row);
					const unsigned int pixel_rows = std::min(4 * rows, h - 4 * row);
					planned.push_back({pixels + offset + row * row_pitch, w, pixel_rows, row_pitch, rows});
				}

				offset += row_pitch * blocks_y;
			}
		}

		if (offset != data_len)
		{
			return false;
		}

		jobs.insert(jobs.end(), planned.begin(), planned.end());
		return true;
	}

	// converts one job in place; thread-safe for disjoint jobs
	inline bool convert(const job& j)
	{
		DirectX::Image src{};
		src.width = j.width;
		src.height = j.height;
		src.format = DXGI_FORMAT_BC3_UNORM;
		src.rowPitch = j.row_pitch;
		src.slicePitch = j.row_pitch * j.block_rows;
		src.pixels = j.blocks;

		// float decode: the interpolated palette as the hardware sees it, no 8-bit rounding
		DirectX::ScratchImage decoded{};
		if (FAILED(DirectX::Decompress(src, DXGI_FORMAT_R32G32B32A32_FLOAT, decoded)))
		{
			return false;
		}

		const auto* rgba = decoded.GetImage(0, 0, 0);
		if (rgba == nullptr)
		{
			return false;
		}

		std::vector<float> rg(2ull * j.width * j.height);
		for (unsigned int y = 0; y < j.height; y++)
		{
			const auto* in = reinterpret_cast<const float*>(rgba->pixels + y * rgba->rowPitch);
			auto* out = rg.data() + 2ull * j.width * y;
			for (unsigned int x = 0; x < j.width; x++)
			{
				out[2 * x + 0] = bc5_r_from_dxt5(in[4 * x + 1]);
				out[2 * x + 1] = bc5_g_from_dxt5(in[4 * x + 3]);
			}
		}

		DirectX::Image flt{};
		flt.width = j.width;
		flt.height = j.height;
		flt.format = DXGI_FORMAT_R32G32_FLOAT;
		flt.rowPitch = 8ull * j.width;
		flt.slicePitch = flt.rowPitch * j.height;
		flt.pixels = reinterpret_cast<std::uint8_t*>(rg.data());

		DirectX::ScratchImage bc5{};
		if (FAILED(DirectX::Compress(flt, DXGI_FORMAT_BC5_SNORM, DirectX::TEX_COMPRESS_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, bc5)))
		{
			return false;
		}

		const std::size_t size = j.row_pitch * j.block_rows;
		if (bc5.GetPixelsSize() != size)
		{
			return false;
		}

		std::memcpy(j.blocks, bc5.GetPixels(), size);
		return true;
	}
}
