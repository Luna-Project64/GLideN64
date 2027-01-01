#pragma once
#include <Types.h>

/*
Code, which is the same for all backends that don't use OpenGL. It knows nothing about them.
*/
namespace native {

	/*
	Constants of all shaders. Each line of a structure is 16 bytes, which is one register of Direct3D,
	thus structures here and their declarations in a shading language have the same layout.
	Every backend has these declarations next to its shaders.
	*/

	// block 0
	struct TextureConstants
	{
		f32 texOffset[2][2];
		f32 cacheScale[2][2];
		f32 cacheOffset[2][2];
		f32 cacheShiftScale[2][2];
		f32 texScale[2]; s32 textureFilterMode; s32 pad0;
		s32 textureFormat[2]; s32 textureConvert; s32 pad1;
		s32 convertParams[4];
		s32 fbMonochrome[2]; s32 fbFixedAlpha[2];
		s32 msTexEnabled[2]; s32 pad2[2];
		f32 minLod; s32 maxTile; s32 enableLod; s32 textureDetail;
	};
	static_assert(sizeof(TextureConstants) == 10 * 16, "Wrong layout");

	// block 1
	struct ColorConstants
	{
		f32 fog[4];
		f32 center[4];
		f32 scale[4];
		f32 blend[4];
		f32 env[4];
		f32 prim[4];
		f32 primLod; f32 k4; f32 k5; f32 pad0;
	};
	static_assert(sizeof(ColorConstants) == 7 * 16, "Wrong layout");

	// block 2
	struct ModeConstants
	{
		s32 blendMux1[4];
		s32 blendMux2[4];
		s32 forceBlendCycle1; s32 forceBlendCycle2; s32 fogUsage; s32 alphaCompareMode;
		s32 alphaDitherMode; s32 colorDitherMode; s32 enableAlphaTest; s32 alphaCvgSel;
		s32 cvgXAlpha; f32 alphaTestValue; s32 depthSource; f32 primDepth;
		s32 enableDepth; s32 enableDepthCompare; s32 enableDepthUpdate; s32 depthMode;
		f32 deltaZ; s32 renderTarget; s32 pad0[2];
	};
	static_assert(sizeof(ModeConstants) == 7 * 16, "Wrong layout");

	// block 3
	struct TargetConstants
	{
		f32 screenScale[2]; f32 depthScale[2];
	};
	static_assert(sizeof(TargetConstants) == 16, "Wrong layout");

	// block 4
	struct LightConstants
	{
		f32 direction[8][4];
		f32 color[8][4];
	};
	static_assert(sizeof(LightConstants) == 16 * 16, "Wrong layout");

	// block 5
	struct RectConstants
	{
		f32 color[4];
	};
	static_assert(sizeof(RectConstants) == 16, "Wrong layout");

	// block 6
	struct SpecialConstants
	{
		f32 color[4];
		f32 textureSize[2]; f32 primDepth; s32 enableAlphaTest;
		f32 gammaLevel; f32 pad0[3];
	};
	static_assert(sizeof(SpecialConstants) == 3 * 16, "Wrong layout");

	// Values, which are used on the CPU to convert vertices.
	struct VertexConstants
	{
		f32 screenScale[2] = {};
		f32 fogScale = 0.0f;
		f32 fogOffset = 0.0f;
		s32 fogUsage = 0;
		bool texturePersp = true;
	};

	struct Constants
	{
		TextureConstants texture;
		ColorConstants colors;
		ModeConstants mode;
		TargetConstants target;
		LightConstants lights;
		RectConstants rect;
		SpecialConstants special;
		VertexConstants vertex;
	};

	// Values for the next draw call. A backend sends changed ones to the GPU.
	Constants & constants();
}
