#include <std_include.hpp>

#include "../include.hpp"
#include "scriptable.hpp"

namespace zonetool::iw9::converter::jup::scriptable
{
	namespace
	{
		namespace target = zonetool::jup;

		unsigned int map_event_type(const unsigned int type)
		{
			if (type <= 0x0B) return type;
			if (type <= 0x1C) return type + 1;
			if (type <= 0x23) return type + 3;
			if (type <= 0x35) return type + 4;
			return type + 5;
		}

		target::ScriptableEventDef* convert_events(const ScriptableEventDef* events, unsigned int count, utils::memory::allocator& allocator);

		target::ScriptableEventEntry0E* convert_entries_0d(const ScriptableEventEntry0D* entries, const unsigned int count,
			utils::memory::allocator& allocator)
		{
			if (!entries || !count)
			{
				return nullptr;
			}

			static_assert(sizeof(target::ScriptableEventEntry0E) == sizeof(ScriptableEventEntry0D));
			const auto result = allocator.allocate_array<target::ScriptableEventEntry0E>(count);
			for (auto i = 0u; i < count; i++)
			{
				std::memcpy(&result[i], &entries[i], sizeof(target::ScriptableEventEntry0E));
				result[i].unknown18 = convert_events(entries[i].unknown18, entries[i].numUnknown18, allocator);
			}
			return result;
		}

		void convert_pfx_event(const ScriptableEventPFXDef& source, target::ScriptableEventPFXDef& dst)
		{
			dst.base = reinterpret_cast<target::ScriptableEventBaseDef*>(source.base);

			std::uint32_t flags = 0;
			if (source.stateful) flags |= 0x001u;
			if (source.useTagAngles) flags |= 0x008u;
			if (source.allowMissingTag) flags |= 0x040u;
			if (source.useRootOnMissingTag) flags |= 0x080u;
			if (source.allowNearestVehicleVelocity) flags |= 0x100u;
			if (source.isViewmodel) flags |= 0x200u;
			if (source.killOnExit) flags |= 0x400u;
			if (source.useDynamicScriptedBeamLength) flags |= 0x800u;
			std::memcpy(&dst.stateful, &flags, sizeof(flags));

			dst.numUnknown20 = static_cast<unsigned char>(source.scrTagCount);
			dst.numUnknown30 = static_cast<unsigned char>(source.scrEndTagCount);
			*reinterpret_cast<float*>(dst.unknownE + 0xA) = source.beamLength;
			dst.unknown20 = reinterpret_cast<unsigned int*>(source.scrTagNames);
			dst.unknown30 = reinterpret_cast<unsigned int*>(source.scrEndTagNames);
			dst.unknown40 = source.unknown40;
			dst.effectAlias = source.effectAlias;
			dst.effectDef.particleSystemDef = reinterpret_cast<target::ParticleSystemDef*>(const_cast<ParticleSystemDef*>(source.effectDef.particleSystemDef));
		}

		void convert_sound_event(const ScriptableEventSoundDef& source, target::ScriptableEventSoundDef& dst)
		{
			dst.base = reinterpret_cast<target::ScriptableEventBaseDef*>(source.base);
			std::memcpy(dst.unknown8, &source.stateful, sizeof(dst.unknown8));
			dst.materialSfxTable = nullptr;
		}

		void convert_event(const ScriptableEventDef& source, target::ScriptableEventDef& dst, utils::memory::allocator& allocator)
		{
			static_assert(sizeof(target::ScriptableEventDef) == sizeof(ScriptableEventDef));

			std::memcpy(&dst, &source, sizeof(target::ScriptableEventDef));
			dst.type = map_event_type(source.type);

			switch (source.type)
			{
			case 0x03:
				dst.data.type03.unknown20 = convert_events(source.data.type03.unknown20, source.data.type03.numUnknown20, allocator);
				dst.data.type03.unknown30 = convert_events(source.data.type03.unknown30, source.data.type03.numUnknown30, allocator);
				break;
			case SCRIPTABLE_EVENT_RANDOM:
				dst.data.random.eventsA = convert_events(source.data.random.eventsA, source.data.random.eventACount, allocator);
				dst.data.random.eventsB = convert_events(source.data.random.eventsB, source.data.random.eventBCount, allocator);
				break;
			case SCRIPTABLE_EVENT_ANIMATION:
				dst.data.animation.eventsAtEnd = convert_events(source.data.animation.eventsAtEnd, source.data.animation.eventAtEndCount, allocator);
				break;
			case 0x0D:
				dst.data.type0E.unknown10 = convert_entries_0d(source.data.type0D.unknown10, source.data.type0D.numUnknown10, allocator);
				break;
			case SCRIPTABLE_EVENT_PFX:
				std::memset(&dst.data, 0, sizeof(dst.data));
				convert_pfx_event(source.data.particleFX, dst.data.particleFX);
				break;
			case SCRIPTABLE_EVENT_SOUND:
				std::memset(&dst.data, 0, sizeof(dst.data));
				convert_sound_event(source.data.sound, dst.data.sound);
				break;
			case 0x1B:
				dst.data.type1C.unknown10 = convert_events(source.data.type1B.unknown10, source.data.type1B.numUnknown10, allocator);
				dst.data.type1C.unknown20 = convert_events(source.data.type1B.unknown20, source.data.type1B.numUnknown20, allocator);
				break;
			case 0x1C:
				dst.data.type1D.unknown18 = convert_events(source.data.type1C.unknown18, source.data.type1C.numUnknown18, allocator);
				dst.data.type1D.unknown28 = convert_events(source.data.type1C.unknown28, source.data.type1C.numUnknown28, allocator);
				break;
			case 0x28:
				dst.data.type2C.unknown28 = convert_events(source.data.type28.unknown28, source.data.type28.numUnknown28, allocator);
				break;
			case 0x2A:
				std::memset(&dst.data, 0, sizeof(dst.data));
				dst.data.type2E.base = reinterpret_cast<target::ScriptableEventBaseDef*>(source.data.type2A.base);
				dst.data.type2E.unknown68 = reinterpret_cast<target::GfxImage*>(source.data.type2A.unknown50);
				dst.data.type2E.unknown70 = source.data.type2A.unknown60;
				dst.data.type2E.unknown78 = source.data.type2A.unknown68;
				dst.data.type2E.unknown80 = source.data.type2A.unknown70;
				dst.data.type2E.unknown88 = source.data.type2A.unknown78;
				break;
			default:
				break;
			}
		}

		target::ScriptableEventDef* convert_events(const ScriptableEventDef* events, const unsigned int count, utils::memory::allocator& allocator)
		{
			if (!events || !count)
			{
				return nullptr;
			}

			const auto result = allocator.allocate_array<target::ScriptableEventDef>(count);
			for (auto i = 0u; i < count; i++)
			{
				convert_event(events[i], result[i], allocator);
			}
			return result;
		}

		target::ScriptableStateDef* convert_states(const ScriptableStateDef* states, const unsigned int count, utils::memory::allocator& allocator)
		{
			if (!states || !count)
			{
				return nullptr;
			}

			static_assert(sizeof(target::ScriptableStateDef) == sizeof(ScriptableStateDef));
			const auto result = allocator.allocate_array<target::ScriptableStateDef>(count);
			for (auto i = 0u; i < count; i++)
			{
				std::memcpy(&result[i], &states[i], sizeof(target::ScriptableStateDef));
				result[i].base.events = convert_events(states[i].base.events, states[i].base.numEvents, allocator);
				if (states[i].data.base)
				{
					const auto base = allocator.allocate<target::ScriptableStateBaseDef>();
					std::memcpy(base, states[i].data.base, sizeof(target::ScriptableStateBaseDef));
					base->events = convert_events(states[i].data.base->events, states[i].data.base->numEvents, allocator);
					result[i].data.base = base;
				}
			}
			return result;
		}

		target::ScriptablePartDef* convert_parts(const ScriptablePartDef* parts, const unsigned int count, utils::memory::allocator& allocator)
		{
			if (!parts || !count)
			{
				return nullptr;
			}

			static_assert(sizeof(target::ScriptablePartDef) == sizeof(ScriptablePartDef));
			const auto result = allocator.allocate_array<target::ScriptablePartDef>(count);
			for (auto i = 0u; i < count; i++)
			{
				std::memcpy(&result[i], &parts[i], sizeof(target::ScriptablePartDef));
				result[i].states = convert_states(parts[i].states, parts[i].numStates, allocator);
			}
			return result;
		}

		target::ScriptableDef* convert(ScriptableDef* asset, utils::memory::allocator& allocator)
		{
			const auto result = allocator.allocate<target::ScriptableDef>();
			result->name.value = asset->name.value;
			result->unknown8 = asset->unknown8;
			result->nextScriptableDef = reinterpret_cast<target::ScriptableDef*>(asset->nextScriptableDef);
			std::memcpy(result->unknown18, &asset->flags, sizeof(asset->flags));
			result->numRootParts = asset->numRootParts;
			result->rootParts = asset->rootParts;
			result->parts = convert_parts(asset->parts, asset->numParts, allocator);
			result->unknown38 = asset->unknown30;
			std::memcpy(result->unknown40, asset->unknown38, sizeof(result->unknown40));
			result->numParts = asset->numParts;
			result->partCount = asset->partCount;
			result->serverInstancedPartCount = asset->serverInstancedPartCount;
			result->serverControlledPartCount = asset->serverControlledPartCount;
			result->serverParts = asset->serverParts;
			std::memcpy(result->unknown50, &asset->unknown48, sizeof(result->unknown50));
			result->numUnknown38 = asset->numUnknown30;
			std::memcpy(result->unknown62, asset->unknown5A, sizeof(result->unknown62));
			result->animationTreeName = asset->animationTreeName;
			std::memcpy(result->unknown6C, asset->unknown64, sizeof(result->unknown6C));
			result->numXModels = asset->numXModels;
			result->models = reinterpret_cast<target::XModel**>(asset->models);
			std::memcpy(result->unknown98, asset->unknown90, sizeof(result->unknown98));
			result->soundBankTransient = nullptr;
			std::memcpy(result->unknownA8, asset->unknownA0, 4);
			*reinterpret_cast<float*>(result->unknownA8 + 4) = 100000000.0f;
			*reinterpret_cast<std::uint32_t*>(result->unknownA8 + 8) = 5000u;
			*reinterpret_cast<std::uint32_t*>(result->unknownA8 + 12) = 100u;
			return result;
		}
	}

	void dump(ScriptableDef* asset)
	{
		utils::memory::allocator allocator;
		const auto converted = convert(asset, allocator);
		target::scriptable_def::dump(converted);
		add_csv_row(target::type_to_string(target::ASSET_TYPE_SCRIPTABLE), target::get_asset_name(target::ASSET_TYPE_SCRIPTABLE, converted));
	}
}
