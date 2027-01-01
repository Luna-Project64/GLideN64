#include <cstddef>
#include <Config.h>
#include <N64.h>
#include <Graphics/NativeCommon/native_Constants.h>
#include <Graphics/NativeCommon/native_Convert.h>
#include "metal_Device.h"
#include "msl_Common.h"

using namespace metal;

namespace msl {

namespace {

/*---------------Constants-------------*/

struct ConstantBlock
{
	const char * type;
	const char * name;
	const char * declaration;			// the layout is described in native_Constants.h
	std::vector<const char *> values;
};

const ConstantBlock constantBlocks[numConstantBlocks] = {
	{ "TextureConstants", "cTexture",
		"  float4 uTexOffset;\n"		// xy - tile 0, zw - tile 1
		"  float4 uCacheScale;\n"
		"  float4 uCacheOffset;\n"
		"  float4 uCacheShiftScale;\n"
		"  float2 uTexScale; int uTextureFilterMode; int pad0;\n"
		"  int2 uTextureFormat; int uTextureConvert; int pad1;\n"
		"  int4 uConvertParams;\n"
		"  int2 uFbMonochrome; int2 uFbFixedAlpha;\n"
		"  int2 uMSTexEnabled; int2 pad2;\n"
		"  float uMinLod; int uMaxTile; int uEnableLod; int uTextureDetail;\n",
		{ "uTexOffset", "uCacheScale", "uCacheOffset", "uCacheShiftScale", "uTexScale", "uTextureFilterMode",
			"uTextureFormat", "uTextureConvert", "uConvertParams", "uFbMonochrome", "uFbFixedAlpha", "uMSTexEnabled",
			"uMinLod", "uMaxTile", "uEnableLod", "uTextureDetail" } },
	{ "ColorConstants", "cColors",
		"  float4 uFogColor;\n"
		"  float4 uCenterColor;\n"
		"  float4 uScaleColor;\n"
		"  float4 uBlendColor;\n"
		"  float4 uEnvColor;\n"
		"  float4 uPrimColor;\n"
		"  float uPrimLod; float uK4; float uK5; float pad0;\n",
		{ "uFogColor", "uCenterColor", "uScaleColor", "uBlendColor", "uEnvColor", "uPrimColor", "uPrimLod", "uK4", "uK5" } },
	{ "ModeConstants", "cMode",
		"  int4 uBlendMux1;\n"
		"  int4 uBlendMux2;\n"
		"  int uForceBlendCycle1; int uForceBlendCycle2; int uFogUsage; int uAlphaCompareMode;\n"
		"  int uAlphaDitherMode; int uColorDitherMode; int uEnableAlphaTest; int uAlphaCvgSel;\n"
		"  int uCvgXAlpha; float uAlphaTestValue; int uDepthSource; float uPrimDepth;\n"
		"  int uEnableDepth; int uEnableDepthCompare; int uEnableDepthUpdate; int uDepthMode;\n"
		"  float uDeltaZ; int uRenderTarget; int2 pad0;\n",
		{ "uBlendMux1", "uBlendMux2", "uForceBlendCycle1", "uForceBlendCycle2", "uFogUsage", "uAlphaCompareMode",
			"uAlphaDitherMode", "uColorDitherMode", "uEnableAlphaTest", "uAlphaCvgSel", "uCvgXAlpha", "uAlphaTestValue",
			"uDepthSource", "uPrimDepth", "uEnableDepth", "uEnableDepthCompare", "uEnableDepthUpdate", "uDepthMode",
			"uDeltaZ", "uRenderTarget" } },
	{ "TargetConstants", "cTarget",
		"  float2 uScreenScale; float2 uDepthScale;\n",
		{ "uScreenScale", "uDepthScale" } },
	{ "LightConstants", "cLights",
		"  float4 uLightDirection[8];\n"
		"  float4 uLightColor[8];\n",
		{ "uLightDirection", "uLightColor" } },
	{ "RectConstants", "cRect",
		"  float4 uRectColor;\n",
		{ "uRectColor" } },
	{ "SpecialConstants", "cSpecial",
		"  float4 uSpecialColor;\n"
		"  float2 uSpecialTextureSize; float uSpecialPrimDepth; int uSpecialEnableAlphaTest;\n"
		"  float uGammaCorrectionLevel; float pad0[3];\n",
		{ "uSpecialColor", "uSpecialTextureSize", "uSpecialPrimDepth", "uSpecialEnableAlphaTest", "uGammaCorrectionLevel" } },
};

std::string header()
{
	std::string res =
		"#include <metal_stdlib>\n"
		"using namespace metal;\n";
	for (const ConstantBlock & block : constantBlocks)
		res += std::string("struct ") + block.type + " {\n" + block.declaration + "};\n";
	for (const ConstantBlock & block : constantBlocks) {
		for (const char * value : block.values)
			res += std::string("#define ") + value + " " + block.name + "." + value + "\n";
	}
	return res;
}

std::string constantArguments()
{
	std::string res;
	for (u32 i = 0; i < numConstantBlocks; ++i)
		res += std::string(", constant ") + constantBlocks[i].type + " & " + constantBlocks[i].name +
			" [[buffer(" + std::to_string(i) + ")]]";
	return res;
}

// Values, which are passed from the vertex shader to the fragment shader.
const char * interpolants =
	"  float4 position [[position]];\n"
	"  float4 shadeColor [[user(color)]];\n"
	"  float2 texCoord0 [[user(texCoord0)]];\n"
	"  float2 texCoord1 [[user(texCoord1)]];\n"
	"  float2 lodTexCoord [[user(lodTexCoord)]];\n"
	"  float numLights [[user(numLights)]];\n";

/*---------------Vertex shaders-------------*/

std::string vertexShaderTriangle(bool _textured)
{
	std::string shader = header();
	shader += std::string("struct VertexOutput {\n") + interpolants +
		"  float clipDistance [[clip_distance]];\n"
		"};\n"
		"struct Vertex {\n"
		"  float4 position [[attribute(0)]];\n"
		"  float4 color [[attribute(1)]];\n"
		"  float2 texCoord [[attribute(2)]];\n"
		"  float numLights [[attribute(3)]];\n"
		"  float clipDistance [[attribute(4)]];\n"
		"};\n";
	if (_textured) {
		shader +=
			"float2 calcTexCoord(float2 texCoord, float2 shiftScale, float2 texOffset, float2 cacheOffset, float2 cacheScale, int filterMode) {\n"
			"  float2 texCoordOut = texCoord*shiftScale;\n"
			"  texCoordOut -= texOffset;\n"
			"  texCoordOut += cacheOffset;\n";
		if (!LegacySm64ToolsHacks)
			shader += "  if (filterMode == 0) texCoordOut -= 0.5;\n";
		shader +=
			"  return texCoordOut*cacheScale;\n"
			"}\n";
	}
	shader += "vertex VertexOutput vertexMain(Vertex v [[stage_in]]" + constantArguments() + ") {\n"
		"  VertexOutput o = {};\n"
		"  o.position = v.position;\n"
		"  o.shadeColor = v.color;\n"
		"  o.numLights = v.numLights;\n"
		"  o.clipDistance = v.clipDistance;\n";
	if (_textured)
		shader +=
			"  float2 texCoord = v.texCoord*uTexScale;\n"
			"  o.texCoord0 = calcTexCoord(texCoord, uCacheShiftScale.xy, uTexOffset.xy, uCacheOffset.xy, uCacheScale.xy, uTextureFilterMode);\n"
			"  o.texCoord1 = calcTexCoord(texCoord, uCacheShiftScale.zw, uTexOffset.zw, uCacheOffset.zw, uCacheScale.zw, uTextureFilterMode);\n"
			"  o.lodTexCoord = texCoord;\n";
	shader +=
		"  return o;\n"
		"}\n";
	return shader;
}

std::string vertexShaderRect(bool _textured)
{
	std::string shader = header();
	shader += std::string("struct VertexOutput {\n") + interpolants +
		"};\n"
		"struct Vertex {\n"
		"  float4 position [[attribute(0)]];\n"
		"  float2 texCoord0 [[attribute(1)]];\n"
		"  float2 texCoord1 [[attribute(2)]];\n"
		"};\n"
		"vertex VertexOutput vertexMain(Vertex v [[stage_in]]" + constantArguments() + ") {\n"
		"  VertexOutput o = {};\n"
		"  o.position = v.position;\n"
		"  o.shadeColor = uRectColor;\n";
	if (_textured)
		shader +=
			"  o.texCoord0 = v.texCoord0;\n"
			"  o.texCoord1 = v.texCoord1;\n";
	shader +=
		"  return o;\n"
		"}\n";
	return shader;
}

struct Attribute
{
	MTL::VertexFormat format;
	size_t offset;
};

metal::Ptr<MTL::VertexDescriptor> createLayout(const std::vector<Attribute> & _attributes, size_t _stride)
{
	auto layout = own(MTL::VertexDescriptor::alloc()->init());
	for (size_t i = 0; i < _attributes.size(); ++i) {
		MTL::VertexAttributeDescriptor * attribute = layout->attributes()->object(i);
		attribute->setFormat(_attributes[i].format);
		attribute->setOffset(_attributes[i].offset);
		attribute->setBufferIndex(vertexBufferIndex);
	}
	layout->layouts()->object(vertexBufferIndex)->setStride(_stride);
	return layout;
}

}

VertexShaders::VertexShaders()
{
	using native::convert::RectVertexNative;
	using native::convert::TriVertex;

	AutoreleaseScope scope;
	const metal::Ptr<MTL::VertexDescriptor> triangleLayout = createLayout({
		{ MTL::VertexFormatFloat4, offsetof(TriVertex, x) },
		{ MTL::VertexFormatFloat4, offsetof(TriVertex, r) },
		{ MTL::VertexFormatFloat2, offsetof(TriVertex, s) },
		{ MTL::VertexFormatFloat, offsetof(TriVertex, numLights) },
		{ MTL::VertexFormatFloat, offsetof(TriVertex, clipDistance) },
	}, sizeof(TriVertex));
	const metal::Ptr<MTL::VertexDescriptor> rectLayout = createLayout({
		{ MTL::VertexFormatFloat4, offsetof(RectVertexNative, x) },
		{ MTL::VertexFormatFloat2, offsetof(RectVertexNative, s0) },
		{ MTL::VertexFormatFloat2, offsetof(RectVertexNative, s1) },
	}, sizeof(RectVertexNative));

	for (int rect = 0; rect < 2; ++rect) {
		for (int textured = 0; textured < 2; ++textured) {
			const std::string source = rect != 0 ? vertexShaderRect(textured != 0) : vertexShaderTriangle(textured != 0);
			VertexShader & shader = m_shaders[rect][textured];
			shader.function = Device::function(device().compile(source), "vertexMain");
			shader.layout = rect != 0 ? rectLayout : triangleLayout;
		}
	}
}

/*---------------FragmentShader-------------*/

std::string FragmentShader::source() const
{
	std::string shader = header();
	shader += std::string("struct Interpolants {\n") + interpolants + "};\n";

	// Order of first members is the same as in the initializer below.
	std::string members, arguments = constantArguments(), initializer;
	for (const ConstantBlock & block : constantBlocks) {
		members += std::string("  constant ") + block.type + " & " + block.name + ";\n";
		initializer += std::string(block.name) + ", ";
	}
	for (const Texture & texture : textures) {
		members += std::string("  ") + texture.type + " " + texture.name + ";\n";
		arguments += std::string(", ") + texture.type + " " + texture.name + " [[texture(" + std::to_string(texture.unit) + ")]]";
		initializer += std::string(texture.name) + ", ";
	}
	for (u32 i = 0; i < numSamplers; ++i) {
		const std::string name = "uSampler" + std::to_string(i);
		members += "  sampler " + name + ";\n";
		arguments += ", sampler " + name + " [[sampler(" + std::to_string(i) + ")]]";
		initializer += name + ", ";
	}
	shader += "struct Shader {\n" + members +
		"  float4 fragCoord;\n"
		"  float4 vShadeColor;\n"
		"  float2 vTexCoord0;\n"
		"  float2 vTexCoord1;\n"
		"  float2 vLodTexCoord;\n"
		"  float vNumLights;\n"
		"  float imageZ;\n"
		"  float imageDeltaZ;\n"
		"  float4 fragColor;\n"
		"  float fragDepth;\n"
		+ code +
		"};\n";
	initializer += "i.position, i.shadeColor, i.texCoord0, i.texCoord1, i.lodTexCoord, i.numLights, ";

	if (writesDepth || usesImages) {
		shader += std::string(
			"struct Output {\n"
			"  float4 color [[color(0)]];\n") +
			(usesImages ? "  float z [[color(1)]];\n  float deltaZ [[color(2)]];\n" : "") +
			(writesDepth ? "  float depth [[depth(any)]];\n" : "") +
			"};\n"
			"fragment Output fragmentMain(Interpolants i [[stage_in]]" +
			(usesImages ? ", float imageZ [[color(1)]], float imageDeltaZ [[color(2)]]" : "") + arguments + ") {\n"
			"  Shader s = { " + initializer + (usesImages ? "imageZ, imageDeltaZ" : "1.0, 1.0") + ", float4(0.0), 0.0 };\n"
			"  if (!s.run()) discard_fragment();\n"
			"  Output o;\n"
			"  o.color = s.fragColor;\n" +
			(usesImages ? "  o.z = s.imageZ;\n  o.deltaZ = s.imageDeltaZ;\n" : "") +
			(writesDepth ? "  o.depth = s.fragDepth;\n" : "") +
			"  return o;\n"
			"}\n";
	}
	// Without depth images the depth is as far as possible, so the compare always passes.
	shader += std::string("fragment float4 ") + (writesDepth || usesImages ? "fragmentPlain" : "fragmentMain") +
		"(Interpolants i [[stage_in]]" + arguments + ") {\n"
		"  Shader s = { " + initializer + "1.0, 1.0, float4(0.0), 0.0 };\n"
		"  if (!s.run()) discard_fragment();\n"
		"  return s.fragColor;\n"
		"}\n";
	return shader;
}

}
