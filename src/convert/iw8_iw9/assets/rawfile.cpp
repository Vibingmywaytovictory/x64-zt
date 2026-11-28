#include <std_include.hpp>

#include "../include.hpp"
#include "rawfile.hpp"

#include <zlib.h>

namespace zonetool::iw8::converter::iw9::rawfile
{
	namespace
	{
		const std::unordered_map<std::string_view, std::string_view> vision_field_names // iw8 sub_C52C00
		{
			{"NONMKTKNNM", "clut0Image"},
			{"NQNPKMQRLT", "r_ssaoStrength"},
			{"MSLPPMPKSM", "r_mdaoCullDistance"},
			{"TQORTRNQ", "r_mdaoFadeoutDistance"},
			{"LOTQRPQLTP", "r_mdaoBoneSizeThreshold"},
			{"LLQOLROKNQ", "r_skyBlendAmount"},
			{"NSMOTTMQOT", "r_skyBlendFeather"},
			{"MSTOLQOTKN", "fogDensity"},
			{"RPNOKKL", "fogStartDist"},
			{"NTPTLNNQQL", "fogColorIntensity"},
			{"NMLMMNQLSQ", "fogColor"},
			{"TRPROKTLS", "fogMaxOpacity"},
			{"MPNPSMMTTT", "fogSunDensity"},
			{"MLORTTKOLN", "fogSunColorIntensity"},
			{"MRTOMMTTQM", "fogSunColor"},
			{"NKLTMMOOLP", "fogSunBeginFadeAngle"},
			{"NONQQTPNLT", "fogSunEndFadeAngle"},
			{"RLNQONPKS", "fogSunDir"},
			{"NORQKLTPTR", "fogSkyIntensity"},
			{"LOROLOTNMP", "fogSkyMinAngle"},
			{"SPQNRNKQR", "fogSkyMaxAngle"},
			{"LNQNRRPNPP", "tonemapGrainStrength"},
			{"LTTOTTRLTS", "tonemapMode"},
			{"NLMSSPLMPK", "tonemapAuto"},
			{"MRKQQMPTKN", "tonemapAutoExposureAdjustCurve"},
			{"LPKQPKSRKQ", "tonemapExposure"},
			{"NOOTTPORTQ", "tonemapAutoExposureAdjust"},
			{"LTNRTLQOKQ", "tonemapMaxExposure"},
			{"NNRKNLLSQN", "tonemapExposureAdjust"},
			{"MMQMQKSTS", "tonemapAdaptSpeed"},
			{"LSLPLPRQNO", "tonemapDarkEv"},
			{"NLPRMSTSMM", "tonemapMidEv"},
			{"MOPORNQOTQ", "tonemapLightEv"},
			{"MTPSRMRRLP", "tonemapDarkExposureAdjust"},
			{"LRPSSPPPPT", "tonemapMidExposureAdjust"},
			{"NMKNKNMKNN", "tonemapLightExposureAdjust"},
			{"MOSRNQNQTN", "tonemapMinExposureAdjust"},
			{"NSROSTQOSN", "tonemapMaxExposureAdjust"},
			{"LRROOOSOMM", "toneWhitePoint"},
			{"MLNTKKPNMM", "sunshadowSoftness"},
			{"LPSPPMRPMO", "sunshadowSampleSizeNear"},
			{"NKSQTPNOOK", "r_volumeLightScatter"},
			{"LTQQSMPMKN", "r_volumeLightScatterLinearAtten"},
			{"LSNRTORRKM", "r_volumeLightScatterQuadraticAtten"},
			{"NLLMLNPMPM", "r_volumeLightScatterAngularAtten"},
			{"MNQPPKSLMR", "r_volumeLightScatterDepthAttenNear"},
			{"MRQKRNTMRK", "r_volumeLightScatterDepthAttenFar"},
			{"LQLPRTOQKP", "r_volumeLightScatterBackgroundDistance"},
			{"SLLNNNQSP", "r_volumeLightScatterColor"},
			{"OMOQSPLSST", "r_primaryLightTweakDiffuseStrength"},
			{"NPNRRNMSK", "r_primaryLightTweakSpecularStrength"},
		};

		std::string vision_key(const std::string_view name)
		{
			auto hash = 0xCBF29CE484222325ull;
			for (const auto c : name)
			{
				hash ^= static_cast<std::uint8_t>(std::tolower(static_cast<unsigned char>(c)));
				hash *= 0x100000001B3ull;
			}

			return std::format("#x0{:x}", hash);
		}

		std::string read_text(const RawFile* asset)
		{
			if (!asset->compressedLen)
			{
				return std::string(asset->buffer, asset->len);
			}

			std::string text(asset->len, '\0');
			auto size = static_cast<uLongf>(text.size());
			if (uncompress(reinterpret_cast<Bytef*>(text.data()), &size, reinterpret_cast<const Bytef*>(asset->buffer), asset->compressedLen) != Z_OK)
			{
				return {};
			}

			text.resize(size);
			return text;
		}

		std::string convert_vision(const char* name, const std::string& text)
		{
			std::string converted;
			std::vector<std::string> dropped;
			std::istringstream stream(text);
			std::string line;
			while (std::getline(stream, line))
			{
				if (line.ends_with('\r'))
				{
					line.pop_back();
				}

				const auto separator = line.find(' ');
				if (separator == std::string::npos)
				{
					continue;
				}

				const auto key = line.substr(0, separator);
				if (const auto field = vision_field_names.find(key); field != vision_field_names.end())
				{
					converted += std::format("{}{}\n", vision_key(field->second), line.substr(separator));
				}
				else
				{
					dropped.emplace_back(key);
				}
			}

			if (!dropped.empty())
			{
				ZONETOOL_WARNING("rawfile \"%s\": %zu vision keys have no known name and are dropped", name, dropped.size());
			}

			return converted;
		}

		bool is_passthrough(const std::string_view name, const RawFile* asset)
		{
			return !asset->len || name.ends_with(".gsc");
		}
	}

	zonetool::iw9::RawFile* convert(RawFile* asset, utils::memory::allocator& allocator)
	{
		const std::string_view name = asset->name;
		const auto converted = allocator.allocate<zonetool::iw9::RawFile>();
		converted->name = zonetool::iw9::xhash_named(name);

		if (is_passthrough(name, asset))
		{
			converted->compressedLen = asset->compressedLen;
			converted->len = asset->len;
			converted->buffer = asset->buffer;
			return converted;
		}

		if (name.starts_with("vision/") && name.ends_with(".vision"))
		{
			const auto text = convert_vision(asset->name, read_text(asset));
			converted->len = static_cast<int>(text.size());
			converted->buffer = allocator.duplicate_string(text);
			return converted;
		}

		return nullptr;
	}

	void dump(RawFile* asset)
	{
		utils::memory::allocator allocator;
		const auto converted = convert(asset, allocator);
		if (!converted)
		{
			ZONETOOL_WARNING("rawfile \"%s\" is not converted, its format is not proven for IW9", asset->name);
			return;
		}

		zonetool::iw9::rawfile::dump(converted);
		add_csv_row("rawfile", asset->name);
	}
}
