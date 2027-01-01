#include "d3d11_Constants.h"

namespace d3d11 {

Constants & constants()
{
	static Constants * instance = new Constants;
	return *instance;
}

const char * Constants::hlsl()
{
	return
		"cbuffer TextureConstants : register(b0) {\n"
		"  float4 uTexOffset;\n"		// xy - tile 0, zw - tile 1
		"  float4 uCacheScale;\n"
		"  float4 uCacheOffset;\n"
		"  float4 uCacheShiftScale;\n"
		"  float2 uTexScale; int uTextureFilterMode; int uTexturePad0;\n"
		"  int2 uTextureFormat; int uTextureConvert; int uTexturePad1;\n"
		"  int4 uConvertParams;\n"
		"  int2 uFbMonochrome; int2 uFbFixedAlpha;\n"
		"  int2 uMSTexEnabled; int2 uTexturePad2;\n"
		"  float uMinLod; int uMaxTile; int uEnableLod; int uTextureDetail;\n"
		"};\n"
		"cbuffer ColorConstants : register(b1) {\n"
		"  float4 uFogColor;\n"
		"  float4 uCenterColor;\n"
		"  float4 uScaleColor;\n"
		"  float4 uBlendColor;\n"
		"  float4 uEnvColor;\n"
		"  float4 uPrimColor;\n"
		"  float uPrimLod; float uK4; float uK5; float uColorPad0;\n"
		"};\n"
		"cbuffer ModeConstants : register(b2) {\n"
		"  int4 uBlendMux1;\n"
		"  int4 uBlendMux2;\n"
		"  int uForceBlendCycle1; int uForceBlendCycle2; int uFogUsage; int uAlphaCompareMode;\n"
		"  int uAlphaDitherMode; int uColorDitherMode; int uEnableAlphaTest; int uAlphaCvgSel;\n"
		"  int uCvgXAlpha; float uAlphaTestValue; int uDepthSource; float uPrimDepth;\n"
		"  int uEnableDepth; int uEnableDepthCompare; int uEnableDepthUpdate; int uDepthMode;\n"
		"  float uDeltaZ; int uRenderTarget; int2 uModePad0;\n"
		"};\n"
		"cbuffer TargetConstants : register(b3) {\n"
		"  float2 uScreenScale; float2 uDepthScale;\n"
		"};\n"
		"cbuffer LightConstants : register(b4) {\n"
		"  float4 uLightDirection[8];\n"
		"  float4 uLightColor[8];\n"
		"};\n"
		"cbuffer RectConstants : register(b5) {\n"
		"  float4 uRectColor;\n"
		"};\n"
		"cbuffer SpecialConstants : register(b6) {\n"
		"  float4 uSpecialColor;\n"
		"  float2 uSpecialTextureSize; float uSpecialPrimDepth; int uSpecialEnableAlphaTest;\n"
		"  float uGammaCorrectionLevel; float3 uSpecialPad0;\n"
		"};\n";
}

bool Constants::init()
{
	native::constants() = native::Constants();
	if (!(texture.init() && colors.init() && mode.init() && target.init() && lights.init() && rect.init() && special.init()))
		return false;
	ID3D11Buffer * buffers[] = { texture.buffer(), colors.buffer(), mode.buffer(), target.buffer(),
		lights.buffer(), rect.buffer(), special.buffer() };
	device().ctx()->VSSetConstantBuffers(0, 7, buffers);
	device().ctx()->PSSetConstantBuffers(0, 7, buffers);
	return true;
}

void Constants::destroy()
{
	texture.destroy();
	colors.destroy();
	mode.destroy();
	target.destroy();
	lights.destroy();
	rect.destroy();
	special.destroy();
}

void Constants::upload()
{
	const native::Constants & values = native::constants();
	texture.upload(values.texture);
	colors.upload(values.colors);
	mode.upload(values.mode);
	target.upload(values.target);
	lights.upload(values.lights);
	rect.upload(values.rect);
	special.upload(values.special);
}

}
