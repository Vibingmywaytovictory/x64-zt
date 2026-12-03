#pragma once

#include "structs.hpp"

namespace zonetool::iw8
{
	enum GfxPixelFormat_164 : std::uint32_t
	{
		GFX_PF_164_R16G16B16A16 = 0xC,
		GFX_PF_164_R16_SNORM = 0xD,
		GFX_PF_164_UNKNOWN_E = 0xE,
		GFX_PF_164_UNKNOWN_F = 0xF,
		GFX_PF_164_R16F = 0x10,
		GFX_PF_164_R11G11B10F = 0x22,
		GFX_PF_164_BC1 = 0x23,
		GFX_PF_164_BC7_SRGB = 0x2F,
		GFX_PF_164_R8G8B8A8_SNORM = 0x30,
	};

	struct PhysicsFXShape_164
	{
		const char* name;
		unsigned int havokDataSize;
		char* havokData;
		const char* soundAlias;
		float soundMinImpulse;
		float soundMaxImpulse;
		float soundMinImpulseVolume;
		float soundMaxImpulseVolume;
		char __pad0[8];
	}; assert_sizeof(PhysicsFXShape_164, 0x38);

	struct XAnimParts_164
	{
		const char* name;
		scr_string_t* names;
		char* dataByte;
		short* dataShort;
		int* dataInt;
		short* randomDataShort;
		char* randomDataByte;
		int* randomDataInt;
		XAnimIndices indices;
		XAnimNotifyInfo* notify;
		XAnimNotifyInfo* extraNotify;
		XAnimDeltaPart* deltaPart;
		unsigned int randomDataShortCount;
		unsigned int randomDataByteCount;
		unsigned int indexCount;
		float framerate;
		float frequency;
		unsigned int dataByteCount;
		unsigned short dataShortCount;
		unsigned short dataIntCount;
		unsigned short randomDataIntCount;
		unsigned short numframes;
		unsigned char flags;
		unsigned char boneCount[10];
		unsigned char notifyCount;
		unsigned char extraNotifyCount;
		unsigned char assetType;
		unsigned char ikType;
		unsigned char fingerPoseType;
		unsigned short blendShapeWeightCount;
		scr_string_t* blendShapeWeightNames;
		unsigned short* blendShapeWeights;
	}; assert_sizeof(XAnimParts_164, 0xA8);
	assert_offsetof(XAnimParts_164, extraNotify, 0x50);
	assert_offsetof(XAnimParts_164, deltaPart, 0x58);
	assert_offsetof(XAnimParts_164, notifyCount, 0x8B);
	assert_offsetof(XAnimParts_164, extraNotifyCount, 0x8C);
	assert_offsetof(XAnimParts_164, blendShapeWeightNames, 0x98);
	assert_offsetof(XAnimParts_164, blendShapeWeights, 0xA0);

	struct XSurface_164
	{
		unsigned short flags;
		unsigned short vertCount;
		unsigned short triCount;
		unsigned short blendShapeTargetCount;
		unsigned char rigidVertListCount;
		unsigned char subdivLevelCount;
		unsigned short ugbID;
		unsigned int extra0C;
		unsigned int hash;
		unsigned short blendVertCounts[8];
		unsigned int blendVertSize;
		unsigned int sharedXyzDataOffset;
		unsigned int sharedSelfVisibilityDataOffset;
		unsigned int sharedTexCoordDataOffset;
		unsigned int sharedTangentFrameDataOffset;
		unsigned int sharedIndexDataOffset;
		unsigned int sharedTriClusterDataOffset;
		unsigned int sharedColorDataOffset;
		unsigned int sharedSecondUVDataOffset;
		unsigned int sharedNormalTransformDataOffset;
		unsigned int sharedTensionAccumTableOffset;
		unsigned int sharedTensionDataOffset;
		unsigned int __pad1;
		XSurfaceShared* shared;
		PackedLmapCoords* lmapCoords;
		XRigidVertList* rigidVertLists;
		unsigned short* blendVerts;
		XSurfaceSubdivInfo* subdiv;
		DObjPartBits partBits;
		Bounds surfBounds;
		Bounds* childBounds;
		BlendShapesPerVert* blendShapesPerVert;
		BlendShapesRecalcTangentFrameData* blendShapesRecalcTangentFrameData;
	}; assert_sizeof(XSurface_164, 0xD0);
	assert_offsetof(XSurface_164, blendVertSize, 0x24);
	assert_offsetof(XSurface_164, sharedXyzDataOffset, 0x28);
	assert_offsetof(XSurface_164, sharedIndexDataOffset, 0x38);
	assert_offsetof(XSurface_164, shared, 0x58);
	assert_offsetof(XSurface_164, surfBounds, 0xA0);
	assert_offsetof(XSurface_164, blendShapesPerVert, 0xC0);

	struct MaterialTechnique_164
	{
		const char* name;
		MaterialTechniqueType type;
		unsigned short flags;
		unsigned char pipelineStateInputLayoutCount;
		unsigned char vertexDeclInputLayout[16];
		char __pad0;
		Packed128* pipelineStates;
		char __pad1[0x20];
		MaterialInputLayout* inputLayout;
		MaterialVertexShader* vertexShader;
		MaterialHullShader* hullShader;
		MaterialDomainShader* domainShader;
		MaterialPixelShader* pixelShader;
		unsigned char perPrimArgCount;
		unsigned char perObjArgCount;
		unsigned char stableArgCount;
		unsigned char neverArgCount;
		unsigned short perPrimArgSize;
		unsigned short perObjArgSize;
		unsigned short stableArgSize;
		unsigned char colorRtCount;
		unsigned char renderTargetFormatCount;
		MaterialRenderTargetFormat* renderTargetFormats;
		unsigned __int64 customBufferFlags;
		unsigned int customSamplerFlags;
		unsigned char precompiledIndex;
		unsigned char stageConfig;
		GfxStateBits stateBits;
		MaterialShaderArgument* args;
	}; assert_sizeof(MaterialTechnique_164, 0xB0);
	assert_offsetof(MaterialTechnique_164, pipelineStates, 0x20);
	assert_offsetof(MaterialTechnique_164, args, 0xA8);

	struct SndAliasStrings_164
	{
		const char* aliasName;
		const char* secondaryAliasName;
		unsigned int id;
		unsigned int secondaryId;
		const char* subtitle;
		const char* extraString;
	}; assert_sizeof(SndAliasStrings_164, 0x28);

	struct SndAliasParams_164
	{
		unsigned int contextType;
		unsigned int contextValue;
		unsigned int context2Type;
		unsigned int context2Value;
		unsigned int duck;
		char stereoSpreadMaxAngle;
		char masterPriority;
		char __pad16[2];
		unsigned int surfaceFlags;
		int sequence;
		unsigned char body[0x84];
		float masterPercentage;
		float masterSlavePercentage;
		float masterThreshold;
	}; assert_sizeof(SndAliasParams_164, 0xB0);

	struct SndAlias_164
	{
		const char* assetFileName;
		unsigned int assetId;
		short maxDuration_dsec;
		short __pad0E;
		SndAliasStrings_164* strings;
		SndAliasParams_164* params;
	}; assert_sizeof(SndAlias_164, 0x20);

	struct SndMusicAsset_164
	{
		char data[0x7C];
	}; assert_sizeof(SndMusicAsset_164, 0x7C);

	struct SndMusicState_164
	{
		char name[64];
		unsigned int id;
		SndMusicAsset_164 intro;
		SndMusicAsset_164 exit;
		unsigned short loopCount;
		unsigned short __pad0;
		SndMusicAsset_164* loops;
		unsigned short* loopIndices;
		char tail[0x18];
	}; assert_sizeof(SndMusicState_164, 0x168);
	assert_offsetof(SndMusicState_164, loopCount, 0x13C);
	assert_offsetof(SndMusicState_164, loops, 0x140);
	assert_offsetof(SndMusicState_164, loopIndices, 0x148);

	struct GfxWorldSurfaces_164
	{
		unsigned int count;
		unsigned int surfDataCount;
		unsigned int litOpaqueSurfsBegin;
		unsigned int litOpaqueSurfsEnd;
		unsigned int litDecalSurfsBegin;
		unsigned int litDecalSurfsEnd;
		unsigned int litTransSurfsBegin;
		unsigned int litTransSurfsEnd;
		unsigned int emissiveSurfsBegin;
		unsigned int emissiveSurfsEnd;
		unsigned int extraCount28;
		unsigned int extraCount2C;
		unsigned int extraCount30;
		unsigned int __pad34;
		GfxSurface* surfaces;
		unsigned short* extraShort40;
		Bounds* surfaceBounds;
		unsigned int* extraInt50;
		unsigned int* extraInt58;
		unsigned int* extraInt60;
		unsigned int* extraInt68;
		unsigned int* extraInt70;
		GfxDrawSurf* surfaceMaterials;
		GfxWorldSurfData* surfData;
		GfxWrappedBuffer surfDataBuffer;
	}; assert_sizeof(GfxWorldSurfaces_164, 0xC8);
	assert_offsetof(GfxWorldSurfaces_164, surfaces, 0x38);
	assert_offsetof(GfxWorldSurfaces_164, surfaceBounds, 0x48);
	assert_offsetof(GfxWorldSurfaces_164, surfaceMaterials, 0x78);
	assert_offsetof(GfxWorldSurfaces_164, surfData, 0x80);

	struct GfxPrecomputedSkyIllumination_164
	{
		GfxPrecomputedSkyIllumination base;
		char extra[0x20];
	}; assert_sizeof(GfxPrecomputedSkyIllumination_164, 0x80);

	struct GfxWorldExtraBlock_164
	{
		GfxImage* image;
		char extra[0x18];
	}; assert_sizeof(GfxWorldExtraBlock_164, 0x20);

	struct GfxWorld_164
	{
		char headerBeforeSurfaces[offsetof(GfxWorld, surfaces)];
		GfxWorldSurfaces_164 surfaces;
		GfxWorldStaticModels smodels;
		GfxWorldExtraBlock_164 extra688;
		char middleBlock[offsetof(GfxWorld, precomputedSkyIllumination) - offsetof(GfxWorld, draw)];
		GfxPrecomputedSkyIllumination_164 precomputedSkyIllumination;
		char tailBlock[sizeof(GfxWorld) - (offsetof(GfxWorld, precomputedSkyIllumination) + sizeof(GfxPrecomputedSkyIllumination))];
	}; assert_sizeof(GfxWorld_164, 0x4610);
	assert_offsetof(GfxWorld_164, surfaces, 0xC8);
	assert_offsetof(GfxWorld_164, smodels, 0x190);
	assert_offsetof(GfxWorld_164, extra688, 0x688);
	assert_offsetof(GfxWorld_164, precomputedSkyIllumination, 0x3DF0);

	struct ClientTriggers_164
	{
		ClientMapTriggers trigger;
		unsigned int triggerStringLength;
		char* triggerString;
		short* visionSetTriggers;
		unsigned short* triggerType;
		vec3_t* origins;
		float* scriptDelay;
		float* priority;
		short* audioTriggers;
		short* blendLookup;
		short* npcTriggers;
		short* audioStateIds;
		SndBankTransient** detailSoundBank;
		CTAudRvbPanInfo* audioRvbPanInfo;
		unsigned int* extraAudio98;
		short* parent;
		ClientEntityLinkToDef** linkTo;
		SpatialPartition_Tree* spatialTree;
	}; assert_sizeof(ClientTriggers_164, 0xB8);
	assert_offsetof(ClientTriggers_164, audioRvbPanInfo, 0x90);
	assert_offsetof(ClientTriggers_164, extraAudio98, 0x98);
	assert_offsetof(ClientTriggers_164, parent, 0xA0);

	struct SpawnGroupPoint_164
	{
		char data[0x14];
	}; assert_sizeof(SpawnGroupPoint_164, 0x14);

	struct SpawnGroupNameEntry_164
	{
		const char* name;
		char data[0x30];
	}; assert_sizeof(SpawnGroupNameEntry_164, 0x38);

	struct SpawnGroupCluster_164
	{
		unsigned char count;
		char __pad0[7];
		short* points;
	}; assert_sizeof(SpawnGroupCluster_164, 0x10);

	struct SpawnGroupSubZone_164
	{
		unsigned short __unk0;
		unsigned short countA;
		unsigned int __pad1;
		short* arrayA;
		unsigned short countB;
		char __pad2[6];
		short* arrayB;
	}; assert_sizeof(SpawnGroupSubZone_164, 0x20);

	struct SpawnGroupZone_164
	{
		const char* name;
		char data[0x1C];
		unsigned char subCount;
		char __pad0[3];
		SpawnGroupSubZone_164* subZones;
	}; assert_sizeof(SpawnGroupZone_164, 0x30);

	struct SpawnGroupTail_164
	{
		const char* name;
		char __pad0[8];
		char* bytes;
		char __pad1[8];
	}; assert_sizeof(SpawnGroupTail_164, 0x20);

	struct SpawnGroup_164
	{
		unsigned char nameEntryCount;
		char __pad0[7];
		SpawnGroupNameEntry_164* nameEntries;
		unsigned short pointCount;
		char __pad1[6];
		SpawnGroupPoint_164* points;
		unsigned short clusterCount;
		char __pad2[6];
		SpawnGroupCluster_164* clusters;
		unsigned short zoneCount;
		char __pad3[6];
		SpawnGroupZone_164* zones;
		unsigned short tailCount;
		char __pad4[6];
		SpawnGroupTail_164* tails;
	}; assert_sizeof(SpawnGroup_164, 0x50);

	struct ClientSideSoundExtra58_164
	{
		char __pad0[0x18];
		SndAliasLookup effectSound;
		SndAliasList* aliasList;
		char __pad1[0x10];
	}; assert_sizeof(ClientSideSoundExtra58_164, 0x38);

	struct ClientSideSoundExtra68_164
	{
		char __pad0[0x18];
		SndAliasLookup effectSound;
		SndAliasList* aliasList;
		char __pad1[0x198];
	}; assert_sizeof(ClientSideSoundExtra68_164, 0x1C0);

	struct ClientSideExtra98_164
	{
		scr_string_t strA;
		scr_string_t strB;
		char data[0x1C];
	}; assert_sizeof(ClientSideExtra98_164, 0x24);

	struct ClientSideEffects_164
	{
		unsigned int oneshotEffectCount;
		ClientOneshotEffectDef* oneshotEffects;
		SpatialPartition_Tree* oneshotEffectsTree;
		unsigned int oneshotSoundCount;
		unsigned int* oneshotSoundIndices;
		unsigned int exploderCount;
		ClientExploderDef* exploders;
		unsigned int intervalSoundCount;
		ClientIntervalSoundDef* intervalSounds;
		unsigned int loopSoundCount;
		ClientLoopSoundDef* loopSounds;
		unsigned int extra58Count;
		ClientSideSoundExtra58_164* extra58;
		unsigned int extra68Count;
		ClientSideSoundExtra68_164* extra68;
		SpatialPartition_Tree* soundsSpatialTree;
		unsigned int reactiveEntCount;
		ClientReactiveEntDef* reactiveEnts;
		SpatialPartition_Tree* reactiveSpatialTree;
		unsigned int extra98Count;
		ClientSideExtra98_164* extra98;
		unsigned int extraA8Count;
		short* extraA8;
	}; assert_sizeof(ClientSideEffects_164, 0xB8);
	assert_offsetof(ClientSideEffects_164, extra58Count, 0x58);
	assert_offsetof(ClientSideEffects_164, extra68Count, 0x68);
	assert_offsetof(ClientSideEffects_164, soundsSpatialTree, 0x78);
	assert_offsetof(ClientSideEffects_164, reactiveEnts, 0x88);
	assert_offsetof(ClientSideEffects_164, extra98, 0xA0);
	assert_offsetof(ClientSideEffects_164, extraA8, 0xB0);

	struct MapEnts_164
	{
		char beforeClientTrigger[offsetof(MapEnts, clientTrigger)];
		ClientTriggers_164 clientTrigger;
		char betweenClientTriggerAndSpawnGroup[offsetof(MapEnts, spawnGroupLoot) - (offsetof(MapEnts, clientTrigger) + sizeof(ClientTriggers))];
		SpawnGroup_164 spawnGroupLoot;
		ClientSideEffects_164 clientSideEffects;
		char tail[sizeof(MapEnts) - (offsetof(MapEnts, clientSideEffects) + sizeof(ClientSideEffects))];
	}; assert_sizeof(MapEnts_164, 0x470);
	assert_offsetof(MapEnts_164, clientTrigger, 0x68);
	assert_offsetof(MapEnts_164, spawnGroupLoot, 0x2D8);
	assert_offsetof(MapEnts_164, clientSideEffects, 0x328);
	assert_offsetof(MapEnts_164, tail, 0x3E0);

	struct ParticleSystemDef_164
	{
		const char* name;
		ParticleEmitterDef* emitterDefs;
		ParticleScriptedInputNodeDef* scriptedInputNodeDefs;
		int version;
		int numEmitters;
		int numScriptedInputNodes;
		unsigned int flags;
		int occlusionOverrideEmitterIndex;
		ParticlePhaseOptions phaseOptions;
		float drawFrustumCullRadius;
		float updateFrustumCullRadius;
		float sunDistance;
		int preRollMSec;
	}; assert_sizeof(ParticleSystemDef_164, 0x40);

	struct StClutterBlock_164
	{
		StreamKey* streamKey;
		unsigned int tileCount;
		unsigned int __pad0;
		unsigned int* tileDataA;
		unsigned int* tileDataB;
		GfxWrappedBuffer bufferA;
		unsigned int wordCount;
		unsigned int __pad1;
		unsigned int* bitmask;
		GfxWrappedBuffer bufferB;
		char tail[0x80];
	}; assert_sizeof(StClutterBlock_164, 0x130);
	assert_offsetof(StClutterBlock_164, bufferA, 0x20);
	assert_offsetof(StClutterBlock_164, wordCount, 0x60);
	assert_offsetof(StClutterBlock_164, bitmask, 0x68);
	assert_offsetof(StClutterBlock_164, bufferB, 0x70);

	struct StTerrainGrid_164
	{
		StTerrainGrid grid;
		unsigned int streamKeyCount;
		unsigned int __pad14;
		StreamKey** streamKeys;
	}; assert_sizeof(StTerrainGrid_164, 0x20);

	struct StTerrainClutterLayer_164
	{
		char data[0x50];
	}; assert_sizeof(StTerrainClutterLayer_164, 0x50);

	struct StDiskTerrainSurface_164
	{
		char prefixA[offsetof(StDiskTerrainSurface, grid)];
		StTerrainGrid_164 grid;
		char mid[offsetof(StDiskTerrainSurface, layerMaterialsCount) - (offsetof(StDiskTerrainSurface, grid) + sizeof(StTerrainGrid))];
		char prefixB[offsetof(StDiskTerrainSurface, clutterSampleBitmask) - offsetof(StDiskTerrainSurface, layerMaterialsCount)];
		StClutterBlock_164 clutterBlock;
		unsigned int layerMaskMapIdxsCount;
		unsigned short* layerMaskMapIdxs;
		GfxImage* heightMap;
		GfxImage* cutoutMap;
		GfxImage* combinedAlbedoMap;
		GfxImage* combinedNogMap;
		GfxImage* extraMap;
		float combinedMapStreamRadiusInvSq;
		unsigned int lightmapIndex;
		char tail[8];
	}; assert_sizeof(StDiskTerrainSurface_164, 0x298);
	assert_offsetof(StDiskTerrainSurface_164, grid, 0x30);
	assert_offsetof(StDiskTerrainSurface_164, prefixB, 0xB0);
	assert_offsetof(StDiskTerrainSurface_164, clutterBlock, 0x120);
	assert_offsetof(StDiskTerrainSurface_164, layerMaskMapIdxsCount, 0x250);
	assert_offsetof(StDiskTerrainSurface_164, heightMap, 0x260);
	assert_offsetof(StDiskTerrainSurface_164, extraMap, 0x280);

	struct ScriptableEventModel_164
	{
		ScriptableEventModelDef base;
		const char* extraStr20;
	}; assert_offsetof(ScriptableEventModel_164, extraStr20, 0x20);

	struct ScriptableEventObjective_164
	{
		ScriptableEventBaseDef* base;
		char settings[0x30];
		const char* description;
		const char* icon;
		const char* label;
		GfxImage* iconImage;
	}; assert_sizeof(ScriptableEventObjective_164, 0x58);
	assert_offsetof(ScriptableEventObjective_164, description, 0x38);
	assert_offsetof(ScriptableEventObjective_164, iconImage, 0x50);

	struct ScriptableEvent2C_164
	{
		ScriptableEventBaseDef* base;
		const char* str08;
		scr_string_t scr10;
	};

	struct ScriptableEvent2E_164
	{
		ScriptableEventBaseDef* base;
		const char* str08;
		FxCombinedDef fx10;
	};

	struct ScriptableEvent2F_164
	{
		ScriptableEventBaseDef* base;
		const char* str08;
		const char* str10;
		unsigned int countA;
		unsigned int __pad1C;
		ScriptableEventDef* eventsA;
		unsigned int countB;
		unsigned int __pad2C;
		ScriptableEventDef* eventsB;
	};

	struct ScriptableEvent30_164
	{
		ScriptableEventBaseDef* base;
		char pad08[8];
		const char* str10;
	};

	struct ScriptableEvent31_164
	{
		ScriptableEventBaseDef* base;
		unsigned int __unk08;
		unsigned int countA;
		ScriptableEventDef* eventsA;
		unsigned int countB;
		unsigned int __pad1C;
		ScriptableEventDef* eventsB;
	};

	struct ScriptableDef_164
	{
		const char* name;
		ScriptableDef* nextScriptableDef;
		int flags;
		unsigned int numParts;
		ScriptablePartDef* parts;
		unsigned int maxNumDynEntsRequired;
		unsigned int partCount;
		unsigned int serverInstancedPartCount;
		unsigned int serverControlledPartCount;
		unsigned int maxNumDynEntPartsBase;
		unsigned int maxNumDynEntPartsForSpawning;
		unsigned short eventStreamSizeRequiredServer;
		unsigned short eventStreamSizeRequiredClient;
		unsigned int usablePartCount;
		unsigned int ffMemCost;
		scr_string_t animationTreeName;
		XAnim_s** animationTreeDef;
		float viewRadius;
		bool networkLODRangeOverride;
		float networkLODRangeOverrideDistance;
		unsigned int numXModels;
		XModel** models;
		unsigned char spatialActivationMode;
	}; assert_sizeof(ScriptableDef_164, 0x70);
	assert_offsetof(ScriptableDef_164, animationTreeDef, 0x48);
	assert_offsetof(ScriptableDef_164, models, 0x60);

	struct WeaponAnimPackageStateTimers_164
	{
		char data[0x20A];
	}; assert_sizeof(WeaponAnimPackageStateTimers_164, 0x20A);

	struct WeaponSFXPackageSounds_164
	{
		const char* name;
		SndAliasLookup sounds[100];
	}; assert_sizeof(WeaponSFXPackageSounds_164, 0x328);

	struct CameraDef_164
	{
		CameraDef base;
		char extra[0x10];
	}; assert_sizeof(CameraDef_164, 0x188);

	struct BulletPenetration_164
	{
		const char* name;
		float depthTable[7][64];
	}; assert_sizeof(BulletPenetration_164, 0x708);

	struct Camo_164
	{
		Camo base;
		char mid[0x100 - sizeof(Camo)];
		FxCombinedDef fxA;
		unsigned int __pad108;
		scr_string_t extraStrings[4];
		unsigned int __pad11C;
		FxCombinedDef fxB;
	}; assert_sizeof(Camo_164, 0x128);
	assert_offsetof(Camo_164, fxA, 0x100);
	assert_offsetof(Camo_164, extraStrings, 0x10C);
	assert_offsetof(Camo_164, fxB, 0x120);

	struct TriggerEffect_164
	{
		const char* name;
		SndAliasLookup sound;
		char extra[8];
	}; assert_sizeof(TriggerEffect_164, 0x18);

	struct WeaponTrigger_164
	{
		const char* name;
		char pad0[0x10];
		RumbleInfo* rumbleA;
		RumbleInfo* rumbleB;
		char pad1[0x10];
	}; assert_sizeof(WeaponTrigger_164, 0x38);

	struct DWIDataSub1_164
	{
		unsigned short countA;
		unsigned short countB;
		unsigned short countC;
		unsigned short countD;
		char* arrayA;
		float* arrayB;
		float* arrayC;
		float* arrayD;
	}; assert_sizeof(DWIDataSub1_164, 0x28);

	struct DWIDataSub2Entry_164
	{
		unsigned int __unk0;
		unsigned short count;
		unsigned short __pad0;
		unsigned short* items;
	}; assert_sizeof(DWIDataSub2Entry_164, 0x10);

	struct DWIDataSub2_164
	{
		unsigned short countA;
		unsigned short countB;
		unsigned short countC;
		unsigned short countD;
		DWIDataSub2Entry_164* arrayA;
		unsigned int* arrayB;
		float* arrayC;
		float* arrayD;
	}; assert_sizeof(DWIDataSub2_164, 0x28);

	struct DWIData_164
	{
		const char* name;
		DWIDataSub1_164 sub1;
		DWIDataSub2_164 sub2;
	}; assert_sizeof(DWIData_164, 0x58);

	struct AddonMapEnts_164
	{
		const char* name;
		char* entityString;
		int numEntityChars;
		unsigned int __pad14;
		MapTriggers trigger;
		unsigned int havokEntsShapeDataSize;
		unsigned int __pad6C;
		char* havokEntsShapeData;
		unsigned int numSubModels;
		unsigned int __pad7C;
		cmodel_t* cmodels;
		GfxBrushModel* models;
	}; assert_sizeof(AddonMapEnts_164, 0x90);
	assert_offsetof(AddonMapEnts_164, trigger, 0x18);
	assert_offsetof(AddonMapEnts_164, havokEntsShapeDataSize, 0x68);
	assert_offsetof(AddonMapEnts_164, havokEntsShapeData, 0x70);
	assert_offsetof(AddonMapEnts_164, numSubModels, 0x78);
	assert_offsetof(AddonMapEnts_164, cmodels, 0x80);
	assert_offsetof(AddonMapEnts_164, models, 0x88);

	struct PlayerAnimScript_164
	{
		const char* name;
		unsigned int count08;
		unsigned int count0C;
		unsigned int count10;
		unsigned int count14;
		unsigned int count18;
		unsigned int count1C;
		unsigned int count20;
		unsigned int count24;
		unsigned int count28;
		unsigned int count2C;
		char* items30;
		char* items38;
		char* items40;
		char* items48;
		char* items50;
		char* items58;
		char* items60;
		char* items68;
		char* items70;
		short* items78;
		short* items80;
		short* items88;
		short* items90;
		XAnimParts** anims98;
		unsigned int animCountA0;
		unsigned int __padA4;
	}; assert_sizeof(PlayerAnimScript_164, 0xA8);

	struct DDLStruct_164
	{
		char head[8];
		int memberCount;
		int __padC;
		char* members;
		DDLHashTable hashTableUpper;
		DDLHashTable hashTableLower;
	}; assert_sizeof(DDLStruct_164, 0x38);

	struct DDLEnum_164
	{
		int __unk0;
		int memberCount;
		unsigned short* members;
		DDLHashTable hashTable;
	}; assert_sizeof(DDLEnum_164, 0x20);

	struct DDLStructEnumList_164
	{
		int structCount;
		int enumCount;
		DDLStruct_164* structList;
		DDLEnum_164* enumList;
	}; assert_sizeof(DDLStructEnumList_164, 0x18);

	struct DDLByteBuffer_164
	{
		int byteCount;
		char __pad0[0xC];
		char* data;
	}; assert_sizeof(DDLByteBuffer_164, 0x18);

	struct DDLStringTable_164
	{
		int stringCount;
		int __pad0;
		const char** strings;
	}; assert_sizeof(DDLStringTable_164, 0x10);

	struct DDLDef_164
	{
		const char* name;
		char head[0x20];
		DDLStructEnumList_164* structEnumList;
		DDLByteBuffer_164* byteBuffer;
		DDLStringTable_164* stringTable;
		DDLDef_164* next;
		char tail[0x10];
	}; assert_sizeof(DDLDef_164, 0x58);

	struct ASM_Function_164
	{
		int m_FuncID;
		int m_NumParams;
		ASM_Function_Param* m_Params;
		char __pad0[8];
	}; assert_sizeof(ASM_Function_164, 0x18);

	struct ASM_Transition_164
	{
		char head[8];
		ASM_Function_164 m_FuncName;
		char tail[8];
	}; assert_sizeof(ASM_Transition_164, 0x28);

	struct ASM_LogicGroup_164
	{
		char head[8];
		ASM_Function_164 m_InitFunc;
		ASM_Function_164 m_TerminateFunc;
	}; assert_sizeof(ASM_LogicGroup_164, 0x38);

	struct ASM_PlayerState_164
	{
		ASM_Function_164 m_UpdateFunc;
		int __pad18;
		int m_ScriptedAnimNumParams;
		ASM_Function_Param* m_ScriptedAnimParams;
	}; assert_sizeof(ASM_PlayerState_164, 0x28);

	struct ASM_AIState_164
	{
		int __unk0;
		int m_PowerDownNumParams;
		ASM_Function_Param* m_PowerDownParams;
		scr_string_t m_AnimMode;
		scr_string_t m_OrientMode;
		scr_string_t m_AnimModeMP;
		scr_string_t m_OrientModeMP;
	}; assert_sizeof(ASM_AIState_164, 0x20);

	struct ASM_State_164
	{
		ASM_Transition_164* m_Transitions;
		int m_NumTransitions;
		scr_string_t m_Name;
		char __pad10[0x18];
		scr_string_t* m_Subtrees;
		int m_NumSubtrees;
		int __pad34;
		ASM_Function_164 m_PlayAnim;
		ASM_Function_164 m_PlayAnimNoteHandler;
		ASM_Function_164 m_ChooseAnimFunc;
		ASM_Function_164 m_TerminateFunc;
		scr_string_t m_ExitNotify;
		scr_string_t m_FacialState;
		int __padA0;
		int m_DeathNumParams;
		ASM_Function_Param* m_DeathParams;
		int __padB0;
		int m_PainNumParams;
		ASM_Function_Param* m_PainParams;
		int __padC0;
		int m_ExecutionNumParams;
		ASM_Function_Param* m_ExecutionParams;
		union
		{
			ASM_AIState_164* m_AIState;
			ASM_PlayerState_164* m_PlayerState;
		} u;
	}; assert_sizeof(ASM_State_164, 0xD8);
	assert_offsetof(ASM_State_164, m_Subtrees, 0x28);
	assert_offsetof(ASM_State_164, m_PlayAnim, 0x38);
	assert_offsetof(ASM_State_164, m_ExitNotify, 0x98);
	assert_offsetof(ASM_State_164, m_DeathParams, 0xA8);
	assert_offsetof(ASM_State_164, m_ExecutionParams, 0xC8);
	assert_offsetof(ASM_State_164, u, 0xD0);

	struct ASM_AIExtra_164
	{
		int* data0;
		int count8;
		int __padC;
		int* runtime10;
	}; assert_sizeof(ASM_AIExtra_164, 0x18);

	struct AnimsetBlendtreeAlias_164
	{
		scr_string_t name;
		scr_string_t graftNode;
		scr_string_t blendtreeName;
		unsigned int numFuncs;
		ASM_Function_164* funcs;
		void* runtime18;
		void* runtime20;
		char tail[8];
	}; assert_sizeof(AnimsetBlendtreeAlias_164, 0x30);

	struct PlayerAnimsetAliasPatch_164
	{
		unsigned int __unk0;
		unsigned int numStrings;
		scr_string_t* strings;
	}; assert_sizeof(PlayerAnimsetAliasPatch_164, 0x10);

	struct PlayerAnimsetAlias_164
	{
		char head[0x38];
		scr_string_t aimState;
		scr_string_t aimAlias;
		scr_string_t moveTurnState;
		scr_string_t moveTurnAlias;
		char mid[0x14];
		unsigned int numAliasAddons;
		PlayerAnimsetAddonEntry* aliasAddons;
		PlayerAnimsetAliasPatch_164 patchInfo;
	}; assert_sizeof(PlayerAnimsetAlias_164, 0x78);

	struct AnimsetAlias_164
	{
		scr_string_t name;
		scr_string_t animAlias;
		unsigned int numAnims;
		unsigned int numFuncs;
		AnimsetAnim* anims;
		ASM_Function_164* funcs;
		scr_string_t* addons;
		unsigned int numAddons;
		char __pad2C[8];
		scr_string_t curveName;
		union
		{
			AIAnimsetAlias* m_AIAnimsetAlias;
			PlayerAnimsetAlias_164* m_PlayerAnimsetAlias;
		} u;
	}; assert_sizeof(AnimsetAlias_164, 0x40);
	assert_offsetof(AnimsetAlias_164, addons, 0x20);
	assert_offsetof(AnimsetAlias_164, numAddons, 0x28);
	assert_offsetof(AnimsetAlias_164, curveName, 0x34);
	assert_offsetof(AnimsetAlias_164, u, 0x38);

	struct PlayerAnimsetState_164
	{
		char head[0x55];
		unsigned char numConditionTypes;
		unsigned short __pad56;
		PlayerAnimsetState_BakedAliasesPerConditionType* aliasesPerConditionType;
	}; assert_sizeof(PlayerAnimsetState_164, 0x60);

	struct AnimsetState_164
	{
		scr_string_t name;
		scr_string_t notify;
		scr_string_t aimsetTarget;
		scr_string_t aimsetRoot;
		unsigned int numAnimAliases;
		unsigned int numBlendtreeAliases;
		unsigned int numAnims;
		unsigned int __pad1C;
		AnimsetAlias_164* animAliases;
		AnimsetBlendtreeAlias_164* blendtreeAliases;
		void* runtime30;
		unsigned int* animEntryMap;
		char mid[0x20];
		union
		{
			char* m_AIAnimsetState;
			PlayerAnimsetState_164* m_PlayerAnimsetState;
		} u;
	}; assert_sizeof(AnimsetState_164, 0x68);
	assert_offsetof(AnimsetState_164, animAliases, 0x20);
	assert_offsetof(AnimsetState_164, runtime30, 0x30);
	assert_offsetof(AnimsetState_164, animEntryMap, 0x38);
	assert_offsetof(AnimsetState_164, u, 0x60);

	struct PlayerAnimset_164
	{
		unsigned short* packMap;
		unsigned short numPackMapEntries;
		char __pad0A[6];
		unsigned short* unpackMap;
		unsigned short numUnpackMapEntries;
		unsigned short __pad1A;
		scr_string_t patchName;
		char tail[8];
	}; assert_sizeof(PlayerAnimset_164, 0x28);

	struct VehicleSoundGroup_164
	{
		SndAliasLookup alias;
		char data[0x18];
	}; assert_sizeof(VehicleSoundGroup_164, 0x20);

	struct VehicleVfxGroup_164
	{
		FootstepVFX* surfaceEffects;
		char data[0x10];
	}; assert_sizeof(VehicleVfxGroup_164, 0x18);

	struct VehiclePhysicsDef_164
	{
		char pad000[0x20];
		scr_string_t physics_wheelBones[12];
		char pad050[0x170];
		SndAliasLookup physics_rcpBoostSound;
		char pad1C8[0xA8];
		scr_string_t treads_firstBones[2];
		char pad278[0x50];
		VehicleSoundGroup_164 sndImpactHard;
		char pad2E8[0x08];
		VehicleSoundGroup_164 sndGroups[12];
		VehicleVfxGroup_164 vfxGroups[12];
	}; assert_sizeof(VehiclePhysicsDef_164, 0x590);
	assert_offsetof(VehiclePhysicsDef_164, physics_rcpBoostSound, 0x1C0);
	assert_offsetof(VehiclePhysicsDef_164, sndImpactHard, 0x2C8);
	assert_offsetof(VehiclePhysicsDef_164, sndGroups, 0x2F0);
	assert_offsetof(VehiclePhysicsDef_164, vfxGroups, 0x470);

	struct VehicleAnimParts_164
	{
		XAnimParts* anim[2];
	}; assert_sizeof(VehicleAnimParts_164, 0x10);

	struct VehicleDef_164
	{
		const char* name;
		char pad008[0x08];
		const char* useHintString;
		char pad018[0x1C];
		scr_string_t doorBones[4];
		char pad044[0x04];
		CameraDef* cameraDef;
		CameraDef* killCamDef;
		char pad058[0xA0];
		VehiclePhysicsDef_164 vehiclePhysicsDef;
		char pad688[0x78];
		FxCombinedDef vehHelicopterGroundFx;
		FxCombinedDef vehHelicopterGroundWaterFx;
		char pad710[0x218];
		scr_string_t ssAnimTree;
		char pad92C[0x04];
		VehicleAnimParts_164 ssAnimParts[33];
		FxCombinedDef ssThrustFxLoop;
		FxCombinedDef ssJukeFx;
		RumbleInfo* ssIdleRumble;
		RumbleInfo* ssSmallRumble;
		RumbleInfo* ssMedRumble;
		RumbleInfo* ssLargeRumble;
		SndAliasLookup rattleLoop;
		char padB78[0x08];
		SndAliasLookup airLoop;
		char padB88[0x08];
		SndAliasLookup engineLoop;
		char padB98[0x10];
		SndAliasLookup hoverLoop;
		char padBB0[0x10];
		SndAliasLookup boostLoop;
		char padBC8[0x08];
		SndAliasLookup ssThrustLoop;
		char padBD8[0x08];
		SndAliasLookup boostStart;
		SndAliasLookup boostStop;
		SndAliasLookup boostDepleted;
		SndAliasLookup boostUnavailable;
		SndAliasLookup jukeLeft;
		SndAliasLookup jukeRight;
		SndAliasLookup jukeUpDown;
		SndAliasLookup jukeBack;
		SndAliasLookup jukeFront;
		SndAliasLookup flightOn;
		SndAliasLookup flightOff;
		char padC38[0x08];
		SndAliasLookup hardCollision;
		SndAliasLookup softCollision;
		char padC50[0xB0];
		const char* turretWeaponName;
		WeaponCompleteDef* turretWeapon;
		char padD10[0x28];
		SndAliasLookup turretSpinSnd;
		SndAliasLookup turretStopSnd;
		char padD48[0x14];
		scr_string_t trophyTags[4];
		char padD6C[0x04];
		FxCombinedDef trophyExplodeFx;
		FxCombinedDef trophyFlashFx;
		Material* compassFriendlyIcon;
		Material* compassEnemyIcon;
		Material* compassFriendlyAltIcon;
		Material* compassEnemyAltIcon;
		char padDA0[0x08];
		SndBankTransient* detailSoundBankNPC;
		SndBankTransient* detailSoundBankPlayer;
		SndAliasLookup idleLowSnd;
		SndAliasLookup idleHighSnd;
		SndAliasLookup engineLowSnd;
		SndAliasLookup engineHighSnd;
		SndAliasLookup fallbackIdleLowSnd;
		SndAliasLookup fallbackIdleHighSnd;
		SndAliasLookup fallbackEngineLowSnd;
		SndAliasLookup fallbackEngineHighSnd;
		char padDF8[0x04];
		scr_string_t audioOriginTag;
		SndAliasLookup mainRotorLowRpmSnd;
		SndAliasLookup mainRotorOperatingRpmSnd;
		SndAliasLookup mainRotorOperatingEffortSnd;
		SndAliasLookup tailRotorLowRpmSnd;
		SndAliasLookup tailRotorOperatingRpmSnd;
		SndAliasLookup tailRotorOperatingEffortSndLeft;
		SndAliasLookup tailRotorOperatingEffortSndRight;
		SndAliasLookup physicsHeliStartup;
		SndAliasLookup physicsHeliShutdown;
		SndAliasLookup turbineLowRpmSnd;
		SndAliasLookup turbineOperatingRpmSnd;
		SndAliasLookup revLowFidelityMod;
		SndAliasLookup revHighFidelityMod;
		SndAliasLookup engineStartUpSnd;
		SndAliasLookup engineShutdownSnd;
		SndAliasLookup engineIdleSnd;
		SndAliasLookup engineSustainSnd;
		SndAliasLookup engineRampUpSnd;
		SndAliasLookup engineRampDownSnd;
		SndAliasLookup suspensionSoftSnd;
		SndAliasLookup suspensionHardSnd;
		SndAliasLookup collisionSnd;
		SndAliasLookup speedSnd;
		SndAliasLookup extraSndEB8;
		char padEC0[0x08];
		SndAliasLookup extraSndEC8;
		SndAliasLookup extraSndED0;
		char padED8[0x68];
		SndAliasLookup extraSndF40;
		char padF48[0x08];
		SndAliasLookup extraSndF50;
		SndAliasLookup extraSndF58;
		SndAliasLookup extraSndF60;
		SndAliasLookup extraSndF68;
		char padF70[0x08];
		SndAliasLookup extraSndF78;
		char padF80[0x08];
		SndAliasLookup extraSndF88;
		char padF90[0x08];
		SndAliasLookup extraSndF98;
		char padFA0[0x08];
		SndAliasLookup extraSndFA8;
		char padFB0[0x08];
		SndAliasLookup extraSndFB8;
		char padFC0[0x08];
		const char* surfaceSndName;
		char padFD0[0x10];
		const char* soundTriggerOverrideZone;
		char padFE8[0x10];
		const char* globalVisionSettings;
		const char* mapVisionSettings;
		const char* luiCrosshairWidget;
		char pad1010[0x20];
	}; assert_sizeof(VehicleDef_164, 0x1030);
	assert_offsetof(VehicleDef_164, vehiclePhysicsDef, 0xF8);
	assert_offsetof(VehicleDef_164, ssAnimParts, 0x930);
	assert_offsetof(VehicleDef_164, turretWeapon, 0xD08);
	assert_offsetof(VehicleDef_164, audioOriginTag, 0xDFC);
	assert_offsetof(VehicleDef_164, surfaceSndName, 0xFC8);
	assert_offsetof(VehicleDef_164, luiCrosshairWidget, 0x1008);

	struct WeaponDef_164
	{
		const char* szOverlayName;
		char* extraData08;
		XModel* models[17];
		WeaponAnimPackage* szXAnims;
		WeaponAnimPackage* szXAnimsRightHanded;
		WeaponAnimPackage* szXAnimsLeftHanded;
		XAnimParts* turretRaiseAnim;
		XAnimParts* turretIdleAnim;
		XAnimParts* turretFireAnim;
		XAnimParts* extraTurretAnims[4];
		char pad0E8[0xD0];
		const char* szModeName;
		scr_string_t* notetrackRumbleMapKeys;
		scr_string_t* notetrackRumbleMapValues;
		scr_string_t* notetrackFXMapKeys;
		FxCombinedDef* notetrackFXMapValues;
		scr_string_t* notetrackFXMapTagValues;
		FxCombinedDef* extraNotetrackFXValues;
		scr_string_t* extraNotetrackFXTags;
		char pad1F8[0x80];
		WeaponVFXPackage* vfxPackage;
		WeaponSFXPackage* sfxPackage;
		char pad288[0x10];
		Material* reticleCenter;
		Material* reticleSide;
		Material* reticleOnePiece;
		char pad2B0[0x120];
		XModel* worldClipModel;
		XModel* rocketModel;
		GfxImage* hudIcon;
		GfxImage* pickupIcon;
		GfxImage* dangerIconImg;
		GfxImage* throwBackIconImg;
		Material* dangerIconMat;
		Material* throwBackIconMat;
		char pad410[0x18];
		const char* szAmmoName;
		char pad430[0x08];
		const char* szSharedAmmoCapName;
		char pad440[0x68];
		ADSOverlay overlay;
		char pad518[0xC0];
		SwaySettings swaySettings;
		char pad6D8[0xC0];
		XModel* projectileModel;
		char pad7A0[0x08];
		FxCombinedDef projExplosionEffect;
		FxCombinedDef projDudEffect;
		FxCombinedDef projTimeoutEffect;
		char pad7C0[0x30];
		float* parallelBounce;
		float* perpendicularBounce;
		FxCombinedDef vmProjBodyEffect;
		FxCombinedDef projBodyEffect;
		FxCombinedDef projTrailEffect;
		FxCombinedDef projBeaconEffect;
		char pad820[0x18];
		FxCombinedDef projIgnitionEffect;
		char pad840[0x5B0];
		int numWeaponOffsetPatterns;
		int __padDF4;
		WeaponOffsetPatternDescription* weaponOffsetPatterns;
		int numWeaponOffsetPatternsKickOrSnapDecay;
		int __padE04;
		WeaponOffsetPatternDescription** weaponOffsetPatternsKickOrSnapDecay;
		char padE10[0x08];
		const char* accuracyGraphName[2];
		vec2_t* originalAccuracyGraphKnots[2];
		char padE38[0x68];
		const char* szUseHintString;
		const char* dropHintString;
		char padEB0[0x28];
		const char* szScript;
		char padEE0[0x48];
		float* locationDamageMultipliers;
		float* extraLocationDamageMultipliers;
		unsigned char* hitLocPriorityMap;
		unsigned char* extraHitLocPriorityMap;
		char padF48[0x20];
		RumbleInfo* fireRumble;
		RumbleInfo* meleeImpactRumble;
		TriggerEffect_164* triggerEffectA;
		TriggerEffect_164* triggerEffectB;
		char padF88[0x18];
		TracerDef* tracerType;
		TracerDef* overchargeTracerType;
		LaserDef* laserTypeViewModel;
		LaserDef* laserTypeViewModelAlt;
		LaserDef* laserTypeFriendly;
		LaserDef* laserTypeEnemy;
		char padFD0[0x20];
		SndAliasLookup turretOverheatSound;
		FxCombinedDef turretOverheatEffect;
		RumbleInfo* turretBarrelSpinRumble;
		char pad1008[0x10];
		SndAliasLookup turretBarrelSpinMaxSnd;
		SndAliasLookup turretBarrelSpinUpSnd[4];
		SndAliasLookup turretBarrelSpinDownSnd[4];
		SndAliasLookup missileConeSoundAlias;
		SndAliasLookup missileConeSoundAliasAtBase;
		char pad1070[0x78];
		Gesture* shieldGestures[5];
		FxCombinedDef shieldMeleeFx;
		char pad1118[0x10];
		RumbleInfo* shieldHitRumble;
		char pad1130[0x10];
		RumbleInfo* shieldMissRumble;
		char pad1148[0xA0];
		XModel* detonatorWorldModel;
		char pad11F0[0xD8];
		Gesture* gestureAnimation;
		char pad12D0[0x08];
		Gesture* gesturePullback;
		Gesture* gesturePullbackAlt;
		char pad12E8[0x10];
		Gesture* gestureThrow;
		Gesture* gestureThrowAlt;
		char pad1308[0x08];
		Gesture* gestureDetonate;
		Gesture* gestureDetonateAlt;
		char pad1320[0x08];
		FxCombinedDef cameraFireEffect;
		char pad1330[0x38];
		FxCombinedDef chargeMeterEffect;
		SndAliasLookup chargeSounds[10];
		char pad13C0[0x08];
		RumbleInfo* chargeRumble;
		scr_string_t stowTag;
		int __pad13D4;
		XModel* stowOffsetModel;
		scr_string_t stowOffsetAttachTag;
		char pad13E4[0x6C];
		FxCombinedDef deployEffect;
		char pad1458[0x10];
		unsigned int numAnimOverrides;
		int __pad146C;
		AnimOverride* animOverrides;
		CarryAnimOverride carryAnimOverrides[5];
		unsigned int numSfxOverrides;
		int __pad14F4;
		SFXOverride* sfxOverrides;
		unsigned int numVfxOverrides;
		int __pad1504;
		VFXOverride* vfxOverrides;
		char pad1510[0x98];
		RumbleInfo* mountRumble;
		WeaponOffsetPatternScaleInfo mountWeaponOffsetPatternScaleInfo;
		char pad15C0[0xB8];
		WeaponOffsetPatternScaleInfo crouchedWeaponOffsetPatternScaleInfo;
		WeaponOffsetPatternScaleInfo proneWeaponOffsetPatternScaleInfo;
		BallisticInfo ballisticInfo;
		BallisticInfo extraBallisticInfo;
		char pad16E8[0x10];
		WeaponEntityNotify* notifyTypes[2];
		char pad1708[0x28];
		const char* extraString1730;
		WeaponTrigger_164* weaponTrigger;
	}; assert_sizeof(WeaponDef_164, 0x1740);
	assert_offsetof(WeaponDef_164, models, 0x10);
	assert_offsetof(WeaponDef_164, szModeName, 0x1B8);
	assert_offsetof(WeaponDef_164, overlay, 0x4A8);
	assert_offsetof(WeaponDef_164, swaySettings, 0x5D8);
	assert_offsetof(WeaponDef_164, weaponOffsetPatterns, 0xDF8);
	assert_offsetof(WeaponDef_164, accuracyGraphName, 0xE18);
	assert_offsetof(WeaponDef_164, locationDamageMultipliers, 0xF28);
	assert_offsetof(WeaponDef_164, triggerEffectA, 0xF78);
	assert_offsetof(WeaponDef_164, animOverrides, 0x1470);
	assert_offsetof(WeaponDef_164, mountRumble, 0x15A8);
	assert_offsetof(WeaponDef_164, ballisticInfo, 0x1698);
	assert_offsetof(WeaponDef_164, weaponTrigger, 0x1738);

	struct WeaponCompleteDef_164
	{
		const char* szInternalName;
		WeaponDef_164* weapDef;
		int* runtime10;
		const char* szDisplayName;
		const char* szAltWeaponName;
		scr_string_t* hideTags;
		AttachmentList attachments[15];
		unsigned int numNotetrackSoundMappings;
		int __pad124;
		scr_string_t* notetrackSoundMapKeys;
		scr_string_t* notetrackSoundMapValues;
		unsigned int numNotetrackOverrides;
		int __pad13C;
		NoteTrackToSoundEntry* notetrackOverrides;
		unsigned int numNotetrackSuitEntries;
		int __pad14C;
		NoteTrackToSuitSoundEntry* notetrackSuitEntries;
		char pad158[0xA0];
		Material* killIconMat;
		Material* dpadIconMat;
		Material* dpadIconInactiveMat;
		GfxImage* killIconImg;
		GfxImage* dpadIconImg;
		GfxImage* dpadIconInactiveImg;
		char pad228[0x1C];
		unsigned short accuracyGraphKnotCount[2];
		vec2_t* accuracyGraphKnots[2];
		char pad258[0x08];
		const char* szAdsrName;
		const char* szWeapClassName;
		char pad270[0x08];
		const char* szXAnimName;
		const char* szLUICrosshairWidget;
		const char* extraString288;
	}; assert_sizeof(WeaponCompleteDef_164, 0x290);
	assert_offsetof(WeaponCompleteDef_164, attachments, 0x30);
	assert_offsetof(WeaponCompleteDef_164, notetrackOverrides, 0x140);
	assert_offsetof(WeaponCompleteDef_164, killIconMat, 0x1F8);
	assert_offsetof(WeaponCompleteDef_164, accuracyGraphKnotCount, 0x244);
	assert_offsetof(WeaponCompleteDef_164, szAdsrName, 0x260);
	assert_offsetof(WeaponCompleteDef_164, extraString288, 0x288);

	struct AttGeneral_164
	{
		char pad00[0x18];
		Material* reticleCenter;
		Material* reticleSide;
		Material* reticleOnePiece;
		char pad30[0x08];
		const char* szLUICrosshairWidget;
	}; assert_sizeof(AttGeneral_164, 0x40);

	struct AttProjectile_164
	{
		char pad00[0x40];
		XModel* projectileModel;
		char pad48[0x08];
		FxCombinedDef projExplosionEffect;
		char pad58[0x08];
		SndAliasLookup projExplosionSound;
		char pad68[0x08];
		FxCombinedDef projDudEffect;
		FxCombinedDef projTimeoutEffect;
		SndAliasLookup projDudSound;
		SndAliasLookup projTimeoutSound;
		char pad90[0x10];
		FxCombinedDef vmProjBodyEffect;
		FxCombinedDef projBodyEffect;
		FxCombinedDef projTrailEffect;
		FxCombinedDef projBeaconEffect;
		char padC0[0x08];
		FxCombinedDef projIgnitionEffect;
		SndAliasLookup projIgnitionSound;
		char padD8[0x30];
	}; assert_sizeof(AttProjectile_164, 0x108);

	struct AttCharged_164
	{
		char pad00[0x28];
		FxCombinedDef chargeMeterEffect;
		SndAliasLookup chargeSounds[10];
		char pad80[0x08];
		RumbleInfo* chargeRumble;
	}; assert_sizeof(AttCharged_164, 0x90);

	struct WeaponAttachment_164
	{
		const char* szInternalName;
		const char* szDisplayName;
		scr_string_t internalName;
		scr_string_t overrideCategoryName;
		char pad018[0x14];
		unsigned int numReticles;
		unsigned int numAltReticles;
		int __pad034;
		int* runtime38;
		XModel* fallbackWorldModel;
		XModel* fallbackViewModel;
		unsigned int numModelVariations;
		int __pad054;
		XModel** worldModelVariations;
		XModel** viewModelVariations;
		scr_string_t attachPoint;
		unsigned int numHideTags;
		scr_string_t* hideTags;
		unsigned int numHideTagsNonViewModel;
		int __pad07C;
		scr_string_t* hideTagsNonViewModel;
		unsigned int numShowTags;
		int __pad08C;
		scr_string_t* showTags;
		ReticleDef** reticles;
		ReticleDef** altReticles;
		char* podA8;
		AttAmmoType* ammotype;
		char* podB8;
		FxCombinedDef fxC0;
		char pad0C8[0x08];
		const char* dynamicAttachmentAnimateSeq;
		const char* dynamicAttachmentIcon;
		char pad0E0[0x08];
		AttAmmoTracer* tracer;
		char* podF0;
		char* podF8;
		char* pod100;
		char* pod108;
		char* pod110;
		AttLaser* laser;
		AttLaser* extraLaser120;
		char* pod128;
		AttGeneral_164* general;
		char* pod138;
		char* pod140;
		char* pod148;
		char* pod150;
		char* pod158;
		char* pod160;
		char* pod168;
		char* pod170;
		char* pod178;
		char* pod180;
		char* pod188;
		char* pod190;
		char* pod198;
		AttADSStanceScales* adsStanceScales;
		char* pod1A8;
		char* pod1B0;
		char* pod1B8;
		char* pod1C0;
		char* pod1C8;
		char* pod1D0;
		char* pod1D8;
		AttADSOverlay* adsOverlay;
		char* pod1E8;
		AttUI* ui;
		AttRumbles* rumbles;
		char pad200[0x08];
		AttProjectile_164* projectile;
		AttCharged_164* charged;
		char* pod218;
		char* pod220;
		char* pod228;
		char* pod230;
		char* pod238;
		char* pod240;
		char* pod248;
		char* pod250;
		char* pod258;
		BallisticInfo* ballisticInfo;
		char* pod268;
		SwaySettings* swaySettings;
		WeaponOffsetPatternScaleInfo* weaponOffsetPatternScaleInfo;
		char* pod280;
		char* pod288;
		SuitAnimPackage** suitAnimPackage;
		char* pod298;
		char* pod2A0;
		float* locationDamage;
		float* extraLocationDamage;
		char pad2B8[0x160];
		const char* szAltModeName;
		const char* szAltModeInactiveName;
		const char* szLUIWeaponInfoWidgetName;
		const char* szLUIWeaponInfoWidgetTag;
		GfxImage* altModeIcon;
		char* pod440;
		char* pod448;
		WeaponTrigger_164** weaponTrigger;
	}; assert_sizeof(WeaponAttachment_164, 0x458);
	assert_offsetof(WeaponAttachment_164, runtime38, 0x38);
	assert_offsetof(WeaponAttachment_164, general, 0x130);
	assert_offsetof(WeaponAttachment_164, adsOverlay, 0x1E0);
	assert_offsetof(WeaponAttachment_164, ballisticInfo, 0x260);
	assert_offsetof(WeaponAttachment_164, suitAnimPackage, 0x290);
	assert_offsetof(WeaponAttachment_164, locationDamage, 0x2A8);
	assert_offsetof(WeaponAttachment_164, szAltModeName, 0x418);
	assert_offsetof(WeaponAttachment_164, weaponTrigger, 0x450);
}
