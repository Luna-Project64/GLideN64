#include <cstdlib>
#include <sstream>
#include <Config.h>
#include <N64.h>
#include <Graphics/CombinerProgram.h>
#include <Graphics/NativeCommon/native_UniformFactory.h>
#include "msl_CombinerProgramBuilder.h"
#include "msl_CombinerProgramImpl.h"
#include "msl_Common.h"

/*
Generator of Metal code for N64 color combiner.
It does the same as glsl_CombinerProgramBuilder.cpp. Functions here are members of
the structure, which is described in msl_Common.h, so they see constants and textures.
*/

using namespace msl;

namespace {

class TextureConvert {
public:
	void setMode(u32 _mode) {
		m_mode = _mode;
	}

	bool getBilerp1() const {
		return (m_mode & 1) != 0;
	}

	bool getBilerp0() const {
		return (m_mode & 2) != 0;
	}

	bool useYUVCoversion() const {
		return (m_mode & 3) != 3;
	}

	bool useTextureFiltering() const {
		return (m_mode & 3) != 0;
	}

private:
	u32 m_mode = 0;
};

u32 g_cycleType = G_CYC_1CYCLE;
TextureConvert g_textureConvert;
CombinerKey::FastPath g_fastPath = CombinerKey::FastPath::CKFP_DISABLED;

/*---------------_compileCombiner-------------*/

const char *ColorInput[] = {
	"combined_color.rgb",
	"readtex0.rgb",
	"readtex1.rgb",
	"uPrimColor.rgb",
	"vec_color.rgb",
	"uEnvColor.rgb",
	"uCenterColor.rgb",
	"uScaleColor.rgb",
	"combined_color.aaa",
	"readtex0.aaa",
	"readtex1.aaa",
	"uPrimColor.aaa",
	"vec_color.aaa",
	"uEnvColor.aaa",
	"float3(lod_frac)",
	"float3(uPrimLod)",
	"float3(0.5 + 0.5*snoise())",
	"float3(uK4)",
	"float3(uK5)",
	"float3(1.0)",
	"float3(0.0)"
};

const char *AlphaInput[] = {
	"combined_color.a",
	"readtex0.a",
	"readtex1.a",
	"uPrimColor.a",
	"vec_color.a",
	"uEnvColor.a",
	"uCenterColor.a",
	"uScaleColor.a",
	"combined_color.a",
	"readtex0.a",
	"readtex1.a",
	"uPrimColor.a",
	"vec_color.a",
	"uEnvColor.a",
	"lod_frac",
	"uPrimLod",
	"0.5 + 0.5*snoise()",
	"uK4",
	"uK5",
	"1.0",
	"0.0"
};

int correctFirstStageParam(int _param)
{
	switch (_param) {
	case G_GCI_TEXEL1:
		return G_GCI_TEXEL0;
	case G_GCI_TEXEL1_ALPHA:
		return G_GCI_TEXEL0_ALPHA;
	}
	return _param;
}

void _correctFirstStageParams(CombinerStage & _stage)
{
	for (int i = 0; i < _stage.numOps; ++i) {
		_stage.op[i].param1 = correctFirstStageParam(_stage.op[i].param1);
		_stage.op[i].param2 = correctFirstStageParam(_stage.op[i].param2);
		_stage.op[i].param3 = correctFirstStageParam(_stage.op[i].param3);
	}
}

int correctSecondStageParam(int _param)
{
	switch (_param) {
	case G_GCI_TEXEL0:
		return G_GCI_TEXEL1;
	case G_GCI_TEXEL1:
		return G_GCI_TEXEL0;
	case G_GCI_TEXEL0_ALPHA:
		return G_GCI_TEXEL1_ALPHA;
	case G_GCI_TEXEL1_ALPHA:
		return G_GCI_TEXEL0_ALPHA;
	}
	return _param;
}

void _correctSecondStageParams(CombinerStage & _stage) {
	for (int i = 0; i < _stage.numOps; ++i) {
		_stage.op[i].param1 = correctSecondStageParam(_stage.op[i].param1);
		_stage.op[i].param2 = correctSecondStageParam(_stage.op[i].param2);
		_stage.op[i].param3 = correctSecondStageParam(_stage.op[i].param3);
	}
}

CombinerInputs _compileCombiner(const CombinerStage & _stage, const char** _Input, std::stringstream & _strShader) {
	bool bBracketOpen = false;
	CombinerInputs inputs;
	for (int i = 0; i < _stage.numOps; ++i) {
		switch (_stage.op[i].op) {
		case LOAD:
			_strShader << "(" << _Input[_stage.op[i].param1] << " ";
			bBracketOpen = true;
			inputs.addInput(_stage.op[i].param1);
			break;
		case SUB:
			_strShader << "- " << _Input[_stage.op[i].param1];
			if (bBracketOpen) {
				_strShader << ")";
				bBracketOpen = false;
			}
			inputs.addInput(_stage.op[i].param1);
			break;
		case ADD:
			_strShader << "+ " << _Input[_stage.op[i].param1];
			if (bBracketOpen) {
				_strShader << ")";
				bBracketOpen = false;
			}
			inputs.addInput(_stage.op[i].param1);
			break;
		case MUL:
			if (bBracketOpen) {
				_strShader << ")";
				bBracketOpen = false;
			}
			_strShader << "*" << _Input[_stage.op[i].param1];
			inputs.addInput(_stage.op[i].param1);
			break;
		case INTER:
			_strShader << "mix(" <<
				_Input[_stage.op[0].param2] << "," <<
				_Input[_stage.op[0].param1] << "," <<
				_Input[_stage.op[0].param3] << ")";
			inputs.addInput(_stage.op[i].param1);
			inputs.addInput(_stage.op[i].param2);
			inputs.addInput(_stage.op[i].param3);
			break;
		}
	}
	if (bBracketOpen)
		_strShader << ")";
	_strShader << ";\n";
	return inputs;
}

/*---------------Parts of fragment shader-------------*/

bool writesDepth()
{
	return DepthFragmentWrite && config.frameBufferEmulation.N64DepthCompare == 0;
}

bool usesFrameBufferInfo()
{
	return config.frameBufferEmulation.enable != 0;
}

bool usesMultisampledTextures()
{
	return usesFrameBufferInfo() && config.video.multisampling > 0;
}

void writeNoise(std::stringstream & _shader)
{
	if (config.generalEmulation.enableNoise == 0) {
		// Dummy noise
		_shader << "float snoise() { return 0.5; }\n";
		return;
	}
	_shader <<
		"float snoise() {\n"
		"  return uTexNoise.read(uint2(fragCoord.xy/uScreenScale)).r;\n"
		"}\n";
}

void writeDither(std::stringstream & _shader)
{
	if (config.generalEmulation.enableNoise == 0)
		return;
	_shader <<
		"float3 colorNoiseDither(float _noise, float3 _color) {\n"
		"  float3 tmpColor = _color*255.0;\n"
		"  int3 iColor = int3(tmpColor);\n"
		"  iColor |= int3(tmpColor*_noise)&7;\n"
		"  return float3(iColor)/255.0;\n"
		"}\n"
		"float alphaNoiseDither(float _noise, float _alpha) {\n"
		"  float tmpAlpha = _alpha*255.0;\n"
		"  int iAlpha = int(tmpAlpha);\n"
		"  iAlpha |= int(tmpAlpha*_noise)&7;\n"
		"  return float(iAlpha)/255.0;\n"
		"}\n";
}

// Depth in [0, 1] range is converted to depth of N64. uDepthScale is prepared for that range.
void writeWriteDepth(std::stringstream & _shader)
{
	if (!DepthFragmentWrite && config.frameBufferEmulation.N64DepthCompare == 0) {
		// Dummy write depth
		_shader << "float writeDepth() { return 0.0; }\n";
		return;
	}
	if ((config.generalEmulation.hacks & hack_RE2) != 0) {
		_shader <<
			"float writeDepth() {\n"
			"  float FragDepth = saturate(fragCoord.z*uDepthScale.x + uDepthScale.y);\n"
			"  int iZ = FragDepth > 0.999 ? 262143 : int(floor(FragDepth*262143.0));\n"
			"  int y0 = clamp(iZ/512, 0, 511);\n"
			"  int x0 = iZ - 512*y0;\n"
			"  uint iN64z = uZlutImage.read(uint2(x0, y0)).r;\n"
			"  return saturate(float(iN64z)/65532.0);\n"
			"}\n";
		return;
	}
	_shader <<
		"float writeDepth() {\n"
		"  if (uDepthSource != 0) return uPrimDepth;\n"
		"  return saturate(fragCoord.z*uDepthScale.x + uDepthScale.y);\n"
		"}\n";
}

void writeN64DepthCompare(std::stringstream & _shader)
{
	if (config.frameBufferEmulation.N64DepthCompare == 0)
		return;
	// Depth images are read once at the beginning and written once at the end, without conditions.
	// It is done by the entry point, see msl_Common.cpp.
	_shader <<
		"bool depth_compare(float curZ, float slope, float bufZ, float bufDeltaZ, thread float & newZ, thread float & newDeltaZ) {\n"
		"  if (uEnableDepth == 0) return true;\n"
		"  float dz, dzMin;\n"
		"  if (uDepthSource == 1) {\n"
		"    dzMin = dz = uDeltaZ;\n"
		"  } else {\n"
		"    dz = 4.0*slope;\n"
		"    dzMin = min(dz, bufDeltaZ);\n"
		"  }\n"
		"  bool bInfront = curZ < bufZ;\n"
		"  bool bFarther = (curZ + dzMin) >= bufZ;\n"
		"  bool bNearer = (curZ - dzMin) <= bufZ;\n"
		"  bool bMax = bufZ == 1.0;\n"
		"  bool bRes = false;\n"
		"  switch (uDepthMode) {\n"
		"    case 1:\n"
		"      bRes = bMax || bNearer;\n"
		"      break;\n"
		"    case 0:\n"
		"    case 2:\n"
		"      bRes = bMax || bInfront;\n"
		"      break;\n"
		"    case 3:\n"
		"      bRes = bFarther && bNearer && !bMax;\n"
		"      break;\n"
		"  }\n"
		"  bRes = bRes || (uEnableDepthCompare == 0);\n"
		"  if (uEnableDepthUpdate != 0 && bRes) {\n"
		"    newZ = curZ;\n"
		"    newDeltaZ = dz;\n"
		"  }\n"
		"  return bRes;\n"
		"}\n"
		"bool depth_render(float Z, float curZ, float bufZ, thread float & newZ, thread float & newDeltaZ) {\n"
		"  if (uEnableDepthCompare != 0 && curZ >= bufZ) return false;\n"
		"  newZ = Z;\n"
		"  newDeltaZ = 0.0;\n"
		"  return true;\n"
		"}\n"
		"bool depth_test(float Z, float curZ, float slope) {\n"
		"  const float bufZ = imageZ;\n"
		"  const float bufDeltaZ = imageDeltaZ;\n"
		"  if (uRenderTarget != 0) return depth_render(Z, curZ, bufZ, imageZ, imageDeltaZ);\n"
		"  return depth_compare(curZ, slope, bufZ, bufDeltaZ, imageZ, imageDeltaZ);\n"
		"}\n";
}

void writeCalcLight(std::stringstream & _shader)
{
	_shader <<
		"void calc_light(float fLights, float3 input_color, thread float3 & output_color) {\n"
		"  output_color = input_color;\n"
		"  int nLights = min(int(floor(fLights + 0.5)), 7);\n"
		"  if (nLights != 0) {\n"
		"    output_color = uLightColor[nLights].rgb;\n"
		"    for (int i = 0; i < nLights; i++) {\n"
		"      float intensity = max(dot(input_color, uLightDirection[i].xyz), 0.0);\n"
		"      output_color += intensity*uLightColor[i].rgb;\n"
		"    }\n"
		"    output_color = saturate(output_color);\n"
		"  }\n"
		"}\n";
}

/*---------------Reading of textures-------------*/

void writeTexSize(std::stringstream & _shader)
{
	_shader <<
		"float2 textureSize(texture2d<float> tex, int lod) {\n"
		"  return float2(tex.get_width(lod), tex.get_height(lod));\n"
		"}\n";
}

void writeTextureFilter(std::stringstream & _shader)
{
	// Samples, which are nearest to the texture coordinates.
	// Original author of 3 point texture filtering: ArthurCarvalho
	// GLSL implementation: twinaphex, mupen64plus-libretro project.
	const char * offsetMsl =
		"  float2 texSize = textureSize(tex, 0);\n"
		"  float2 offset = fract(texCoord*texSize - 0.5);\n"
		"  offset -= step(1.0, offset.x + offset.y);\n";
	const char * read3Msl =
		"  float4 c0 = tex.sample(smp, texCoord - offset/texSize);\n"
		"  float4 c1 = tex.sample(smp, texCoord - float2(offset.x - sign(offset.x), offset.y)/texSize);\n"
		"  float4 c2 = tex.sample(smp, texCoord - float2(offset.x, offset.y - sign(offset.y))/texSize);\n";
	const char * read4Msl =
		"  float4 p0q0 = tex.sample(smp, texCoord - offset/texSize);\n"
		"  float4 p1q0 = tex.sample(smp, texCoord - float2(offset.x - sign(offset.x), offset.y)/texSize);\n"
		"  float4 p0q1 = tex.sample(smp, texCoord - float2(offset.x, offset.y - sign(offset.y))/texSize);\n"
		"  float4 p1q1 = tex.sample(smp, texCoord - (offset - sign(offset))/texSize);\n";
	const char * interpolate4Msl =
		"  float2 interpolationFactor = abs(offset);\n"
		"  float4 pInterp_q0 = mix(p0q0, p1q0, interpolationFactor.x);\n" // Interpolates top row in X direction.
		"  float4 pInterp_q1 = mix(p0q1, p1q1, interpolationFactor.x);\n" // Interpolates bottom row in X direction.
		"  float4 color = mix(pInterp_q0, pInterp_q1, interpolationFactor.y);\n"; // Interpolate in Y direction.

	_shader << "float4 filterTex(texture2d<float> tex, sampler smp, float2 texCoord) {\n";
	switch (config.texture.bilinearMode + config.texture.enableHalosRemoval * 4) {
	case BILINEAR_3POINT:
		_shader << offsetMsl << read3Msl <<
			"  return c0 + abs(offset.x)*(c1-c0) + abs(offset.y)*(c2-c0);\n";
		break;
	case BILINEAR_STANDARD:
		_shader << offsetMsl << read4Msl << interpolate4Msl <<
			"  return color;\n";
		break;
	case BILINEAR_3POINT + 4:
		_shader << offsetMsl << read3Msl <<
			"  if (uEnableAlphaTest == 1) {\n" // Calculate premultiplied color values
			"    c0.rgb *= c0.a;\n"
			"    c1.rgb *= c1.a;\n"
			"    c2.rgb *= c2.a;\n"
			"  }\n"
			"  float4 color = c0 + abs(offset.x)*(c1-c0) + abs(offset.y)*(c2-c0);\n"
			"  if (uEnableAlphaTest == 1) color.rgb /= color.a;\n" // Divide alpha to get actual color value
			"  return color;\n";
		break;
	case BILINEAR_STANDARD + 4:
		_shader << offsetMsl << read4Msl <<
			"  if (uEnableAlphaTest == 1) {\n" // Calculate premultiplied color values
			"    p0q0.rgb *= p0q0.a;\n"
			"    p1q0.rgb *= p1q0.a;\n"
			"    p0q1.rgb *= p0q1.a;\n"
			"    p1q1.rgb *= p1q1.a;\n"
			"  } else if (uCvgXAlpha == 1) {\n" // Use texture bleeding for mk64
			"    if (p0q0.a > p1q0.a) p1q0.rgb = p0q0.rgb;\n"
			"    if (p1q0.a > p0q0.a) p0q0.rgb = p1q0.rgb;\n"
			"    if (p0q1.a > p1q1.a) p1q1.rgb = p0q1.rgb;\n"
			"    if (p1q1.a > p0q1.a) p0q1.rgb = p1q1.rgb;\n"
			"    if (p0q0.a > p0q1.a) p0q1.rgb = p0q0.rgb;\n"
			"    if (p0q1.a > p0q0.a) p0q0.rgb = p0q1.rgb;\n"
			"    if (p1q0.a > p1q1.a) p1q1.rgb = p1q0.rgb;\n"
			"    if (p1q1.a > p1q0.a) p1q0.rgb = p1q1.rgb;\n"
			"  }\n"
			<< interpolate4Msl <<
			"  if (uEnableAlphaTest == 1) color.rgb /= color.a;\n" // Divide alpha to get actual color value
			"  return color;\n";
		break;
	case BILINEAR_ACCELERATED + 4:
	case BILINEAR_NEAREST + 4:
		_shader <<
			"  float4 color = tex.sample(smp, texCoord);\n"
			"  if (uEnableAlphaTest == 1) {\n"
			"    color.rgb *= color.a;\n"
			"    color.rgb /= color.a;\n"
			"  }\n"
			"  return color;\n";
		break;
	default:
		_shader << "  return tex.sample(smp, texCoord);\n";
		break;
	}
	_shader << "}\n";
}

// _filter is false for copy mode, which does not filter textures.
void writeReadTex(std::stringstream & _shader, bool _filter)
{
	const char * readMsl = _filter ?
		"  if (uTextureFilterMode == 0) color = tex.sample(smp, texCoord);\n"
		"  else color = filterTex(tex, smp, texCoord);\n"
		:
		"  color = tex.sample(smp, texCoord);\n";

	if (!usesFrameBufferInfo()) {
		_shader <<
			"float4 readTex(texture2d<float> tex, sampler smp, float2 texCoord) {\n"
			"  float4 color;\n"
			<< readMsl <<
			"  return color;\n"
			"}\n";
		return;
	}

	_shader <<
		"float4 correctFbColor(float4 color, int fbMonochrome, int fbFixedAlpha) {\n"
		"  if (fbMonochrome == 1) color = color.rrrr;\n"
		"  else if (fbMonochrome == 2) color.rgb = float3(dot(float3(0.2126, 0.7152, 0.0722), color.rgb));\n"
		"  else if (fbMonochrome == 3) {\n"
		"    color.rgb = float3(dot(float3(0.2126, 0.7152, 0.0722), color.rgb));\n"
		"    color.a = 0.0;\n"
		"  }\n"
		"  if (fbFixedAlpha == 1) color.a = 0.825;\n"
		"  return color;\n"
		"}\n"
		"float4 readTex(texture2d<float> tex, sampler smp, float2 texCoord, int fbMonochrome, int fbFixedAlpha) {\n"
		"  float4 color;\n"
		"  if (fbMonochrome == 3) color = tex.read(uint2(fragCoord.xy));\n"
		"  else {\n"
		<< readMsl <<
		"  }\n"
		"  return correctFbColor(color, fbMonochrome, fbFixedAlpha);\n"
		"}\n";

	if (!usesMultisampledTextures())
		return;
	_shader <<
		"float4 readTexMS(texture2d_ms<float> mstex, float2 texCoord, int fbMonochrome, int fbFixedAlpha) {\n"
		"  uint2 size = uint2(mstex.get_width(), mstex.get_height());\n"
		"  uint samples = mstex.get_num_samples();\n"
		"  uint2 itexCoord = fbMonochrome == 3 ? uint2(fragCoord.xy) : uint2(clamp(float2(size)*texCoord, float2(0.0), float2(size) - 1.0));\n"
		"  float4 color = float4(0.0);\n"
		"  for (uint i = 0; i < samples; ++i)\n"
		"    color += mstex.read(itexCoord, i);\n"
		"  color /= float(samples);\n"
		"  return correctFbColor(color, fbMonochrome, fbFixedAlpha);\n"
		"}\n";
}

void writeYUVConvert(std::stringstream & _shader)
{
	_shader <<
		"float4 convertYUV(float4 color, int format) {\n"
		"  int4 icolor = int4(color*255.0);\n"
		"  if (format == 1)\n"
		"    icolor.rg -= 128;\n"
		"  int4 iconvert;\n"
		"  iconvert.r = icolor.b + (uConvertParams[0]*icolor.g + 128)/256;\n"
		"  iconvert.g = icolor.b + (uConvertParams[1]*icolor.r + uConvertParams[2]*icolor.g + 128)/256;\n"
		"  iconvert.b = icolor.b + (uConvertParams[3]*icolor.r + 128)/256;\n"
		"  iconvert.a = icolor.b;\n"
		"  return float4(iconvert)/255.0;\n"
		"}\n";
}

void writeMipmap(std::stringstream & _shader)
{
	if (config.generalEmulation.enableLOD == 0) {
		// Fake mipmap
		_shader <<
			"float mipmap(thread float4 & readtex0, thread float4 & readtex1) {\n"
			"  readtex0 = uTex0.sample(uSampler0, vTexCoord0);\n"
			"  readtex1 = uTex1.sample(uSampler1, vTexCoord1);\n"
			"  return uMaxTile == 0 ? 1.0 : uMinLod;\n"
			"}\n";
		return;
	}

	if (config.texture.bilinearMode == BILINEAR_3POINT) {
		const char * offsetMsl =
			"  float2 texSize = textureSize(tex, int(lod));\n"
			"  float2 offset = fract(texCoord*texSize - 0.5);\n"
			"  offset -= step(1.0, offset.x + offset.y);\n";
		_shader <<
			"float4 readTexNormal(texture2d<float> tex, sampler smp, float2 texCoord) {\n"
			"  float lod = 0.0;\n"
			<< offsetMsl <<
			"  float4 c0 = tex.sample(smp, texCoord - offset/texSize);\n"
			"  float4 c1 = tex.sample(smp, texCoord - float2(offset.x - sign(offset.x), offset.y)/texSize);\n"
			"  float4 c2 = tex.sample(smp, texCoord - float2(offset.x, offset.y - sign(offset.y))/texSize);\n"
			"  return c0 + abs(offset.x)*(c1-c0) + abs(offset.y)*(c2-c0);\n"
			"}\n"
			"float4 readTexMipmap(texture2d<float> tex, sampler smp, float2 texCoord, float lod) {\n"
			<< offsetMsl <<
			"  float4 c0 = tex.sample(smp, texCoord - offset/texSize, level(lod));\n"
			"  float4 c1 = tex.sample(smp, texCoord - float2(offset.x - sign(offset.x), offset.y)/texSize, level(lod));\n"
			"  float4 c2 = tex.sample(smp, texCoord - float2(offset.x, offset.y - sign(offset.y))/texSize, level(lod));\n"
			"  return c0 + abs(offset.x)*(c1-c0) + abs(offset.y)*(c2-c0);\n"
			"}\n";
	} else {
		_shader <<
			"float4 readTexNormal(texture2d<float> tex, sampler smp, float2 texCoord) {\n"
			"  return tex.sample(smp, texCoord);\n"
			"}\n"
			"float4 readTexMipmap(texture2d<float> tex, sampler smp, float2 texCoord, float lod) {\n"
			"  return tex.sample(smp, texCoord, level(lod));\n"
			"}\n";
	}

	_shader <<
		"float mipmap(thread float4 & readtex0, thread float4 & readtex1) {\n"
		"  readtex0 = readTexNormal(uTex0, uSampler0, vTexCoord0);\n"
		"  readtex1 = readTexMipmap(uTex1, uSampler1, vTexCoord1, 0.0);\n"
		"\n"
		"  float fMaxTile = float(uMaxTile);\n"
		"  float2 dx = abs(dfdx(vLodTexCoord));\n"
		"  dx *= uScreenScale;\n"
		"  float lod = max(dx.x, dx.y);\n"
		"  bool magnify = lod < 1.0;\n"
		"  float lod_tile = magnify ? 0.0 : floor(log2(floor(lod)));\n"
		"  bool distant = lod > 128.0 || lod_tile >= fMaxTile;\n"
		"  float lod_frac = fract(lod/exp2(lod_tile));\n"
		"  if (magnify) lod_frac = max(lod_frac, uMinLod);\n"
		"  if (uTextureDetail == 0) {\n"
		"    if (distant) lod_frac = 1.0;\n"
		"    else if (magnify) lod_frac = 0.0;\n"
		"  }\n"
		"  if (magnify && ((uTextureDetail & 1) != 0))\n"
		"    lod_frac = 1.0 - lod_frac;\n"
		"  if (uMaxTile == 0) {\n"
		"    if (uEnableLod != 0) {\n"
		"      if ((uTextureDetail & 2) == 0) readtex1 = readtex0;\n"
		"      else if (!magnify) readtex0 = readtex1;\n"
		"    }\n"
		"    return lod_frac;\n"
		"  }\n"
		"  if (uEnableLod == 0) return lod_frac;\n"
		"\n"
		"  lod_tile = min(lod_tile, fMaxTile - 1.0);\n"
		"  float lod_tile_m1 = max(0.0, lod_tile - 1.0);\n"
		"  float lod_tile_p1 = min(fMaxTile - 1.0, lod_tile + 1.0);\n"
		"  float4 lodT = readTexMipmap(uTex1, uSampler1, vTexCoord1, lod_tile);\n"
		"  float4 lodT_m1 = readTexMipmap(uTex1, uSampler1, vTexCoord1, lod_tile_m1);\n"
		"  float4 lodT_p1 = readTexMipmap(uTex1, uSampler1, vTexCoord1, lod_tile_p1);\n"
		"  if (lod_tile < 1.0) {\n"
		"    if (magnify) {\n"
		//     !sharpen && !detail
		"      if (uTextureDetail == 0) readtex1 = readtex0;\n"
		"    } else {\n"
		//     detail
		"      if ((uTextureDetail & 2) != 0) {\n"
		"        readtex0 = lodT;\n"
		"        readtex1 = lodT_p1;\n"
		"      }\n"
		"    }\n"
		"  } else {\n"
		"    if ((uTextureDetail & 2) != 0) {\n"
		"      readtex0 = lodT;\n"
		"      readtex1 = lodT_p1;\n"
		"    } else {\n"
		"      readtex0 = lodT_m1;\n"
		"      readtex1 = lodT;\n"
		"    }\n"
		"  }\n"
		"  return lod_frac;\n"
		"}\n";
}

void writeCallReadTex(std::stringstream & _shader, int _t)
{
	const std::string t = std::to_string(_t);
	const std::string args = "(uTex" + t + ", uSampler" + t + ", vTexCoord" + t;
	if (!usesFrameBufferInfo()) {
		_shader << "  readtex" << t << " = readTex" << args << ");\n";
		return;
	}
	const std::string fbArgs = ", uFbMonochrome[" + t + "], uFbFixedAlpha[" + t + "]);\n";
	if (usesMultisampledTextures())
		_shader <<
			"  if (uMSTexEnabled[" << t << "] != 0) readtex" << t << " = readTexMS(uMSTex" << t << ", vTexCoord" << t << fbArgs <<
			"  else\n";
	_shader << "  readtex" << t << " = readTex" << args << fbArgs;
}

void writeCallReadTex0(std::stringstream & _shader)
{
	if (g_textureConvert.getBilerp0())
		writeCallReadTex(_shader, 0);
	else
		_shader << "  readtex0 = convertYUV(uTex0.sample(uSampler0, vTexCoord0), uTextureFormat[0]);\n";
}

void writeCallReadTex1(std::stringstream & _shader)
{
	if (g_textureConvert.getBilerp1())
		writeCallReadTex(_shader, 1);
	else
		_shader <<
			"  readtex1 = uTex1.sample(uSampler1, vTexCoord1);\n"
			"  if (uTextureConvert != 0) readtex1 = readtex0;\n"
			"  readtex1 = convertYUV(readtex1, uTextureFormat[1]);\n";
}

/*---------------Parts of combiner-------------*/

/*
N64 sign-extension for C component of combiner
if (c > 1.0)
return c - 2.0;

return c;
*/
const char * signExtendColorC = "  color1 = color1 - 2.0*(1.0 - step(color1, float3(1.0)));\n";
const char * signExtendAlphaC = "  alpha1 = alpha1 - 2.0*(1.0 - step(alpha1, 1.0));\n";

/*
N64 sign-extension for ABD components of combiner
if (c > 1.5)
return c - 2.0;

if (c < -0.5)
return c + 2.0;

return c;
*/
const char * signExtendColorABD = "  color1 = color1 + 2.0*step(color1, float3(-0.51)) - 2.0*step(float3(1.51), color1);\n";
const char * signExtendAlphaABD = "  alpha1 = alpha1 + 2.0*step(alpha1, -0.51) - 2.0*step(1.51, alpha1);\n";

/*
N64 color wrap and clamp on floats
See https://github.com/gonetz/GLideN64/issues/661 for reference
if (c < -1.0) return c + 2.0;

if (c < -0.5) return 1;

if (c < 0.0) return 0;

if (c > 2.0) return c - 2.0;

if (c > 1.5) return 0;

if (c > 1.0) return 1;

return c;
*/
const char * clampColor =
	"  float4 wrappedColor = cmbRes + 2.0*step(cmbRes, float4(-0.51)) - 2.0*step(float4(1.51), cmbRes);\n"
	"  float4 clampedColor = saturate(wrappedColor);\n";

const char * alphaTest =
	"  if (uEnableAlphaTest != 0) {\n"
	"    float alphaTestValue = (uAlphaCompareMode == 3) ? snoise() : uAlphaTestValue;\n"
	"    float alphaValue;\n"
	"    if ((uAlphaCvgSel != 0) && (uCvgXAlpha == 0)) {\n"
	"      alphaValue = 0.125;\n"
	"    } else {\n"
	"      alphaValue = saturate(alpha1);\n"
	"    }\n"
	"    if (alphaValue < alphaTestValue) return false;\n"
	"  }\n";

const char * legacyBlender =
	"  if (uFogUsage == 1)\n"
	"    fragColor.rgb = mix(fragColor.rgb, uFogColor.rgb, vShadeColor.a);\n";

void writeBlender1(std::stringstream & _shader)
{
	if (g_fastPath) {
		if (g_cycleType == G_CYC_1CYCLE) {
			// every other modes are just passing
			if (CombinerKey::CKFP_TRANSLUCENT == g_fastPath)
				_shader << "  clampedColor.rgb *= clampedColor.a;\n";
		} else if (g_cycleType == G_CYC_2CYCLE) {
			// Mix fog color in 1st blend cycle, actual formula stuff will be done in the next cycle
			if (g_fastPath != CombinerKey::CKFP_PASS_TWICE)
				_shader << "  clampedColor.rgb = mix(clampedColor.rgb, uFogColor.rgb, vShadeColor.a);\n";
		} else {
			// Currently fast path only works for 1CYCLE and 2CYCLE
			abort();
		}
		return;
	}
	// Rows of muxPM are colors to select from.
	_shader <<
		"  muxPM[0] = clampedColor;\n"
		"  if (uForceBlendCycle1 != 0) {\n"
		"    muxA[0] = clampedColor.a;\n"
		"    float muxa = dot(muxA, float4(uBlendMux1[1] == vprobe));\n"
		"    muxB[0] = 1.0 - muxa;\n"
		"    float4 muxpm0 = muxPM*float4(uBlendMux1[0] == vprobe);\n"
		"    float4 muxpm2 = muxPM*float4(uBlendMux1[2] == vprobe);\n"
		"    float muxb = dot(muxB, float4(uBlendMux1[3] == vprobe));\n"
		"    float4 blend1 = (muxpm0*muxa) + (muxpm2*muxb);\n"
		"    clampedColor.rgb = saturate(blend1.rgb);\n"
		"  } else {\n"
		"    float4 muxpm0 = muxPM*float4(uBlendMux1[0] == vprobe);\n"
		"    clampedColor.rgb = muxpm0.rgb;\n"
		"  }\n";
}

void writeBlender2(std::stringstream & _shader)
{
	if (g_fastPath) {
		// every other modes are just passing
		if (CombinerKey::CKFP_TRANSLUCENT == g_fastPath)
			_shader << "  clampedColor.rgb *= clampedColor.a;\n";
		return;
	}
	_shader <<
		"  muxPM[0] = clampedColor;\n"
		"  muxPM[1] = float4(0.0);\n"
		"  if (uForceBlendCycle2 != 0) {\n"
		"    muxA[0] = clampedColor.a;\n"
		"    float muxa = dot(muxA, float4(uBlendMux2[1] == vprobe));\n"
		"    muxB[0] = 1.0 - muxa;\n"
		"    float4 muxpm0 = muxPM*float4(uBlendMux2[0] == vprobe);\n"
		"    float4 muxpm2 = muxPM*float4(uBlendMux2[2] == vprobe);\n"
		"    float muxb = dot(muxB, float4(uBlendMux2[3] == vprobe));\n"
		"    float4 blend2 = muxpm0*muxa + muxpm2*muxb;\n"
		"    clampedColor.rgb = saturate(blend2.rgb);\n"
		"  } else {\n"
		"    float4 muxpm0 = muxPM*float4(uBlendMux2[0] == vprobe);\n"
		"    clampedColor.rgb = muxpm0.rgb;\n"
		"  }\n";
}

bool needClampColor(const gDPCombine& _combine) {
	if (g_cycleType > G_CYC_2CYCLE)
		return false;

	// check combiners for 1 and 2 cycle (2 cycle if needed)
	bool a0 = _combine.saRGB0 == 15;
	bool b0 = _combine.sbRGB0 == 15;
	bool c0 = _combine.mRGB0  == 31;
	bool d0 = _combine.aRGB0  == 7;

	// Formula looks like (A-B)*C+D. Need clamping when it is possible that "(...-B)*(...)" or "(...)+D"" has overflown.
	// Also exclude mix case like "(A-X)*C+X -> A*C+X*(1-C)" that does not overflow
	bool colorTrivial = c0 || (a0 && b0) || (_combine.saRGB0 == _combine.sbRGB0) || (b0 && d0) || (_combine.sbRGB0 == _combine.aRGB0);
	if (!colorTrivial)
		return true;

	bool Aa0 = _combine.saA0 == 7;
	bool Ab0 = _combine.sbA0 == 7;
	bool Ac0 = _combine.mA0 == 7;
	bool Ad0 = _combine.aA0 == 7;

	bool alphaTrivial = Ac0 || (Aa0 && Ab0) || (_combine.saA0 == _combine.sbA0) || (Ab0 && Ad0) || (_combine.sbA0 == _combine.aA0);
	if (!alphaTrivial)
		return true;

	if (g_cycleType != G_CYC_2CYCLE)
		return false;

	bool a1 = _combine.saRGB1 == 15;
	bool b1 = _combine.sbRGB1 == 15;
	bool c1 = _combine.mRGB1 == 31;
	bool d1 = _combine.aRGB1 == 7;

	bool colorTrivial2 = c1 || (a1 && b1) || (_combine.saRGB1 == _combine.sbRGB1) || (b1 && d1) || (_combine.sbRGB1 == _combine.aRGB1);
	if (!colorTrivial2)
		return true;

	bool Aa1 = _combine.saA1 == 7;
	bool Ab1 = _combine.sbA1 == 7;
	bool Ac1 = _combine.mA1 == 7;
	bool Ad1 = _combine.aA1 == 7;

	bool alphaTrivial2 = Ac1 || (Aa1 && Ab1) || (_combine.saA1 == _combine.sbA1) || (Ab1 && Ad1) || (_combine.sbA1 == _combine.aA1);
	return !alphaTrivial2;
}

bool combinedColorC(const gDPCombine & _combine) {
	if (g_cycleType != G_CYC_2CYCLE)
		return false;
	return _combine.mRGB1 == G_CCMUX_COMBINED;
}

bool combinedAlphaC(const gDPCombine & _combine) {
	if (g_cycleType != G_CYC_2CYCLE)
		return false;
	return _combine.mA1 == G_ACMUX_COMBINED;
}

bool combinedColorABD(const gDPCombine & _combine) {
	if (g_cycleType != G_CYC_2CYCLE)
		return false;
	if (_combine.aRGB1 == G_CCMUX_COMBINED)
		return true;
	if (_combine.saRGB1 == G_CCMUX_COMBINED || _combine.sbRGB1 == G_CCMUX_COMBINED)
		return _combine.mRGB1 != G_CCMUX_0;
	return false;
}

bool combinedAlphaABD(const gDPCombine & _combine) {
	if (g_cycleType != G_CYC_2CYCLE)
		return false;
	if (_combine.aA1 == G_ACMUX_COMBINED)
		return true;
	if (_combine.saA1 == G_ACMUX_COMBINED || _combine.sbA1 == G_ACMUX_COMBINED)
		return _combine.mA1 != G_ACMUX_0;
	return false;
}

CombinerInputs compileCombiner(const CombinerKey & _key, Combiner & _color, Combiner & _alpha, std::string & _strShader)
{
	gDPCombine combine;
	combine.mux = _key.getMux();

	std::stringstream ssShader;

	if (g_cycleType != G_CYC_2CYCLE) {
		_correctFirstStageParams(_alpha.stage[0]);
		_correctFirstStageParams(_color.stage[0]);
	}
	ssShader << "  alpha1 = ";
	CombinerInputs inputs = _compileCombiner(_alpha.stage[0], AlphaInput, ssShader);
	// Simulate N64 color sign-extend.
	if (combinedAlphaC(combine))
		ssShader << signExtendAlphaC;
	else if (combinedAlphaABD(combine))
		ssShader << signExtendAlphaABD;

	if (!_key.noAlpha() && g_cycleType < G_CYC_FILL)
		ssShader << alphaTest;

	ssShader << "  color1 = ";
	inputs += _compileCombiner(_color.stage[0], ColorInput, ssShader);
	// Simulate N64 color sign-extend.
	if (combinedColorC(combine))
		ssShader << signExtendColorC;
	else if (combinedColorABD(combine))
		ssShader << signExtendColorABD;

	if (g_cycleType == G_CYC_2CYCLE) {

		ssShader << "  combined_color = float4(color1, alpha1);\n";
		if (_alpha.numStages == 2) {
			ssShader << "  alpha2 = ";
			_correctSecondStageParams(_alpha.stage[1]);
			inputs += _compileCombiner(_alpha.stage[1], AlphaInput, ssShader);
		}
		else
			ssShader << "  alpha2 = alpha1;\n";

		if (!_key.noAlpha())
			ssShader << "  if (uCvgXAlpha != 0 && alpha2 < 0.125) return false;\n";

		if (_color.numStages == 2) {
			ssShader << "  color2 = ";
			_correctSecondStageParams(_color.stage[1]);
			inputs += _compileCombiner(_color.stage[1], ColorInput, ssShader);
		}
		else
			ssShader << "  color2 = color1;\n";

		ssShader << "  float4 cmbRes = float4(color2, alpha2);\n";
	}
	else {
		if (!_key.noAlpha() && g_cycleType < G_CYC_FILL)
			ssShader << "  if (uCvgXAlpha != 0 && alpha1 < 0.125) return false;\n";

		ssShader << "  float4 cmbRes = float4(color1, alpha1);\n";
	}

	// Simulate N64 color clamp.
	if (needClampColor(combine))
		ssShader << clampColor;
	else
		ssShader << "  float4 clampedColor = cmbRes;\n";

	if (g_cycleType <= G_CYC_2CYCLE && config.generalEmulation.enableNoise != 0)
		ssShader <<
			"  if (uColorDitherMode == 2) clampedColor.rgb = colorNoiseDither(snoise(), clampedColor.rgb);\n"
			"  if (uAlphaDitherMode == 2) clampedColor.a = alphaNoiseDither(snoise(), clampedColor.a);\n";

	if (config.generalEmulation.enableLegacyBlending == 0) {
		if (g_cycleType <= G_CYC_2CYCLE)
			writeBlender1(ssShader);
		if (g_cycleType == G_CYC_2CYCLE)
			writeBlender2(ssShader);

		ssShader << "  fragColor = clampedColor;\n";
	}
	else {
		ssShader << "  fragColor = clampedColor;\n";
		ssShader << legacyBlender;
	}

	_strShader = ssShader.str();
	return inputs;
}

FragmentShader buildFragmentShader(const CombinerKey & _key, const CombinerInputs & _inputs, const std::string & _strCombiner)
{
	const bool bUseLod = _inputs.usesLOD();
	const bool bUseTextures = _inputs.usesTexture();
	const bool bUseHWLight = _inputs.usesHwLighting();

	FragmentShader shader;
	shader.writesDepth = writesDepth();
	shader.usesImages = config.frameBufferEmulation.N64DepthCompare != 0;
	shader.textures = {
		{ 0, "texture2d<float>", "uTex0" },
		{ 1, "texture2d<float>", "uTex1" },
		{ 2, "texture2d<float>", "uTexNoise" },
		{ 3, "texture2d<float>", "uDepthTex" },
		{ 4, "texture2d<uint>", "uZlutImage" },
	};
	if (usesMultisampledTextures()) {
		shader.textures.push_back({ 6, "texture2d_ms<float>", "uMSTex0" });
		shader.textures.push_back({ 7, "texture2d_ms<float>", "uMSTex1" });
	}

	std::stringstream ssShader;

	/* Write functions */
	writeNoise(ssShader);
	if (g_cycleType <= G_CYC_2CYCLE)
		writeDither(ssShader);
	writeWriteDepth(ssShader);
	writeN64DepthCompare(ssShader);
	if (bUseHWLight)
		writeCalcLight(ssShader);
	if (bUseTextures) {
		writeTexSize(ssShader);
		if (bUseLod)
			writeMipmap(ssShader);
		else if (g_cycleType < G_CYC_COPY) {
			if (g_textureConvert.useTextureFiltering()) {
				writeTextureFilter(ssShader);
				writeReadTex(ssShader, true);
			}
			if (g_textureConvert.useYUVCoversion())
				writeYUVConvert(ssShader);
		} else
			writeReadTex(ssShader, false);
	}

	/* Write main */
	ssShader <<
		"bool run() {\n"
		"  fragDepth = writeDepth();\n"
		"  float4 vec_color, combined_color = float4(0.0);\n"
		"  float4 readtex0 = float4(0.0), readtex1 = float4(0.0);\n"
		"  float alpha1, alpha2, lod_frac = 0.0;\n"
		"  float3 color1, color2, input_color;\n";
	// Derivatives are not defined after a conditional return.
	if (shader.usesImages)
		ssShader << "  float depthSlope = fwidth(fragDepth);\n";

	if (g_cycleType <= G_CYC_2CYCLE && !g_fastPath && config.generalEmulation.enableLegacyBlending == 0)
		ssShader <<
			"  const int4 vprobe = int4(0, 1, 2, 3);\n"
			"  float4x4 muxPM = float4x4(float4(0.0), float4(0.0), uBlendColor, uFogColor);\n"
			"  float4 muxA = float4(0.0, uFogColor.a, vShadeColor.a, 0.0);\n"
			"  float4 muxB = float4(0.0, 1.0, 1.0, 0.0);\n";

	if (bUseTextures) {
		if (bUseLod)
			ssShader << "  lod_frac = mipmap(readtex0, readtex1);\n";
		else if (g_cycleType < G_CYC_COPY) {
			if (_inputs.usesTile(0))
				writeCallReadTex0(ssShader);
			if (_inputs.usesTile(1))
				writeCallReadTex1(ssShader);
		} else
			writeCallReadTex(ssShader, 0);
	}

	if (bUseHWLight)
		ssShader << "  calc_light(vNumLights, vShadeColor.rgb, input_color);\n";
	else
		ssShader << "  input_color = vShadeColor.rgb;\n";

	ssShader << "  vec_color = float4(input_color, vShadeColor.a);\n";
	ssShader << _strCombiner;

	if (shader.usesImages)
		ssShader <<
			"  if (!depth_test(fragColor.r, fragDepth, depthSlope)) return false;\n";
	else if (shader.writesDepth)
		ssShader <<
			"  if (uRenderTarget != 0) {\n"
			"    if (uRenderTarget > 1) {\n"
			"      if (fragDepth >= uDepthTex.read(uint2(fragCoord.xy)).r) return false;\n"
			"    }\n"
			"    fragDepth = fragColor.r;\n"
			"  }\n";

	ssShader <<
		"  return true;\n"
		"}\n";

	shader.code = ssShader.str();
	return shader;
}

}

/*---------------CombinerProgramBuilder-------------*/

graphics::CombinerProgram * CombinerProgramBuilder::buildCombinerProgram(Combiner & _color,
																		Combiner & _alpha,
																		const CombinerKey & _key)
{
	g_fastPath = _key.fastPath();
	g_cycleType = _key.getCycleType();
	g_textureConvert.setMode(_key.getBilerp());

	std::string strCombiner;
	CombinerInputs combinerInputs(compileCombiner(_key, _color, _alpha, strCombiner));

	const bool bUseHWLight = !_key.isRectKey() && // Rects not use lighting
							 isHWLightingAllowed() &&
							 combinerInputs.usesShadeColor();
	if (bUseHWLight)
		combinerInputs.addInput(G_GCI_HW_LIGHT);

	// If compilation fails, the program draws nothing. The error is in the log.
	const FragmentShader shader = buildFragmentShader(_key, combinerInputs, strCombiner);
	native::UniformGroups uniforms;
	m_uniformFactory->buildUniforms(combinerInputs, _key, uniforms);
	return new CombinerProgramImpl(_key, combinerInputs,
		m_vertexShaders->get(_key.isRectKey(), combinerInputs.usesTexture()),
		shader, std::move(uniforms));
}

CombinerProgramBuilder::CombinerProgramBuilder()
	: m_vertexShaders(new VertexShaders)
	, m_uniformFactory(new native::CombinerProgramUniformFactory)
	, m_combinerOptionsBits(graphics::CombinerProgram::getShaderCombinerOptionsBits())
{
}

CombinerProgramBuilder::~CombinerProgramBuilder()
{
}

bool CombinerProgramBuilder::isObsolete() const
{
	return m_combinerOptionsBits != graphics::CombinerProgram::getShaderCombinerOptionsBits();
}
