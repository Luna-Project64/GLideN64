#include <cstring>
#include <string>
#include <Config.h>
#include <FrameBuffer.h>
#include <gDP.h>
#include <N64.h>
#include <PaletteTexture.h>
#include <Graphics/Parameters.h>
#include <Graphics/NativeCommon/native_Constants.h>
#include "metal_StateCache.h"
#include "msl_Common.h"
#include "msl_SpecialShaders.h"

extern uint32_t FXAA_ViOrigin;

namespace msl {

	namespace {

	/*---------------Fragment shaders-------------*/

	// Shader, which reads only the texture of unit 0.
	FragmentShader textureShader(const std::string & _code)
	{
		FragmentShader shader;
		shader.textures = { { 0, "texture2d<float>", "uTex0" } };
		shader.code = _code;
		return shader;
	}

	// This color marks texels, which were not drawn.
	const char * testColor = "float4(4.0/255.0, 2.0/255.0, 1.0/255.0, 0.0)";

	FragmentShader shadowMapShader()
	{
		const bool n64Depth = config.frameBufferEmulation.N64DepthCompare != 0;
		FragmentShader shader;
		shader.usesImages = n64Depth;
		shader.textures = {
			{ 0, "texture2d<float>", "uDepthImage" },
			{ 4, "texture2d<uint>", "uZlutImage" },
			{ 5, "texture2d<uint>", "uTlutImage" },
		};
		shader.code = "bool run() {\n";
		shader.code += n64Depth ?
			"  float bufZ = imageZ;\n"
			:
			"  float bufZ = uDepthImage.read(uint2(fragCoord.xy)).r;\n";
		shader.code +=
			"  int iZ = bufZ > 0.999 ? 262143 : int(floor(bufZ*262143.0));\n"
			"  int y0 = clamp(iZ/512, 0, 511);\n"
			"  int x0 = iZ - 512*y0;\n"
			"  uint iN64z = uZlutImage.read(uint2(x0, y0)).r;\n"
			"  float n64z = saturate(float(iN64z)/65532.0);\n"
			"  int index = min(255, int(n64z*255.0));\n"
			"  uint iAlpha = uTlutImage.read(uint2(index, 0)).r;\n"
			"  fragColor = float4(uSpecialColor.rgb, float(iAlpha>>8)/255.0);\n"
			"  return true;\n"
			"}\n";
		return shader;
	}

	FragmentShader texrectDrawShader()
	{
		// Texels, which were not drawn, must not affect the result.
		std::string code = std::string(
			"bool isTestColor(float4 color) {\n"
			"  return all(abs(color - ") + testColor + ") < 0.5/255.0);\n"
			"}\n"
			"float4 readTexel(float2 texCoord, float4 c) {\n"
			"  float4 color = uTex0.sample(uSampler0, texCoord);\n"
			"  return isTestColor(color) ? c : color;\n"
			"}\n"
			"bool run() {\n"
			"  float2 texCoord = vTexCoord0;\n"
			"  float4 c = uTex0.sample(uSampler0, texCoord);\n"
			"  if (isTestColor(c)) return false;\n"
			"  if (uSpecialEnableAlphaTest == 1 && !(c.a > 0.0)) return false;\n";
		if (config.texture.bilinearMode == BILINEAR_STANDARD || config.texture.bilinearMode == BILINEAR_3POINT) {
			// Original author of 3 point texture filtering: ArthurCarvalho
			// GLSL implementation: twinaphex, mupen64plus-libretro project.
			code +=
				"  float2 texSize = float2(uTex0.get_width(), uTex0.get_height());\n"
				"  float2 offset = fract(texCoord*texSize - 0.5);\n"
				"  offset -= step(1.0, offset.x + offset.y);\n"
				"  float4 p0q0 = readTexel(texCoord - offset/texSize, c);\n"
				"  float4 p1q0 = readTexel(texCoord - float2(offset.x - sign(offset.x), offset.y)/texSize, c);\n"
				"  float4 p0q1 = readTexel(texCoord - float2(offset.x, offset.y - sign(offset.y))/texSize, c);\n";
			if (config.texture.bilinearMode == BILINEAR_STANDARD)
				code +=
					"  float4 p1q1 = readTexel(texCoord - (offset - sign(offset))/texSize, c);\n"
					"  float2 interpolationFactor = abs(offset);\n"
					"  float4 pInterp_q0 = mix(p0q0, p1q0, interpolationFactor.x);\n"
					"  float4 pInterp_q1 = mix(p0q1, p1q1, interpolationFactor.x);\n"
					"  fragColor = mix(pInterp_q0, pInterp_q1, interpolationFactor.y);\n";
			else
				code +=
					"  fragColor = p0q0 + abs(offset.x)*(p1q0-p0q0) + abs(offset.y)*(p0q1-p0q0);\n";
		} else {
			code +=
				"  fragColor = c;\n";
		}
		code +=
			"  fragDepth = uSpecialPrimDepth;\n"
			"  return true;\n"
			"}\n";

		FragmentShader shader = textureShader(code);
		shader.writesDepth = DepthFragmentWrite && config.frameBufferEmulation.N64DepthCompare == 0;
		return shader;
	}

	FragmentShader texrectClearShader()
	{
		FragmentShader shader;
		shader.code = std::string("bool run() { fragColor = ") + testColor + "; return true; }\n";
		return shader;
	}

	FragmentShader texrectCopyShader()
	{
		return textureShader("bool run() { fragColor = uTex0.sample(uSampler0, vTexCoord0); return true; }\n");
	}

	FragmentShader gammaCorrectionShader()
	{
		return textureShader(
			"bool run() {\n"
			"  fragColor = uTex0.sample(uSampler0, vTexCoord0);\n"
			"  fragColor.rgb = pow(abs(fragColor.rgb), float3(1.0/uGammaCorrectionLevel));\n"
			"  return true;\n"
			"}\n");
	}

	FragmentShader orientationCorrectionShader()
	{
		return textureShader("bool run() { fragColor = uTex0.sample(uSampler0, 1.0 - vTexCoord0); return true; }\n");
	}

	FragmentShader textDrawerShader()
	{
		return textureShader(
			"bool run() {\n"
			"  fragColor = pow(abs(uTex0.sample(uSampler0, vTexCoord0).r), 1.0/1.8)*uSpecialColor;\n"
			"  return true;\n"
			"}\n");
	}

	// Port of the shader from glsl_FXAA.cpp. Authors and license are listed there.
	FragmentShader fxaaShader()
	{
		return textureShader(
			"bool run() {\n"
			"  const float FXAA_REDUCE_MIN = 1.0/128.0;\n"
			"  const float FXAA_REDUCE_MUL = 1.0/8.0;\n"
			"  const float FXAA_SPAN_MAX = 8.0;\n"
			"  float2 inverseVP = 1.0/uSpecialTextureSize;\n"
			"  float2 uv = vTexCoord0;\n"
			"  float3 rgbNW = uTex0.sample(uSampler0, uv + float2(-1.0, -1.0)*inverseVP).xyz;\n"
			"  float3 rgbNE = uTex0.sample(uSampler0, uv + float2(1.0, -1.0)*inverseVP).xyz;\n"
			"  float3 rgbSW = uTex0.sample(uSampler0, uv + float2(-1.0, 1.0)*inverseVP).xyz;\n"
			"  float3 rgbSE = uTex0.sample(uSampler0, uv + float2(1.0, 1.0)*inverseVP).xyz;\n"
			"  float4 texColor = uTex0.sample(uSampler0, uv);\n"
			"  float3 rgbM = texColor.xyz;\n"
			"  float3 luma = float3(0.299, 0.587, 0.114);\n"
			"  float lumaNW = dot(rgbNW, luma);\n"
			"  float lumaNE = dot(rgbNE, luma);\n"
			"  float lumaSW = dot(rgbSW, luma);\n"
			"  float lumaSE = dot(rgbSE, luma);\n"
			"  float lumaM = dot(rgbM, luma);\n"
			"  float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));\n"
			"  float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));\n"
			"  float2 dir;\n"
			"  dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));\n"
			"  dir.y = ((lumaNW + lumaSW) - (lumaNE + lumaSE));\n"
			"  float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE)*(0.25*FXAA_REDUCE_MUL), FXAA_REDUCE_MIN);\n"
			"  float rcpDirMin = 1.0/(min(abs(dir.x), abs(dir.y)) + dirReduce);\n"
			"  dir = clamp(dir*rcpDirMin, -FXAA_SPAN_MAX, FXAA_SPAN_MAX)*inverseVP;\n"
			"  float3 rgbA = 0.5*(\n"
			"    uTex0.sample(uSampler0, uv + dir*(1.0/3.0 - 0.5)).xyz +\n"
			"    uTex0.sample(uSampler0, uv + dir*(2.0/3.0 - 0.5)).xyz);\n"
			"  float3 rgbB = rgbA*0.5 + 0.25*(\n"
			"    uTex0.sample(uSampler0, uv + dir*-0.5).xyz +\n"
			"    uTex0.sample(uSampler0, uv + dir*0.5).xyz);\n"
			"  float lumaB = dot(rgbB, luma);\n"
			"  fragColor = float4(lumaB < lumaMin || lumaB > lumaMax ? rgbA : rgbB, texColor.a);\n"
			"  return true;\n"
			"}\n");
	}

	/*---------------SpecialShader-------------*/

	native::SpecialConstants & specialConstants()
	{
		return native::constants().special;
	}

	template<class Base = graphics::ShaderProgram>
	class SpecialShader : public Base
	{
	public:
		SpecialShader(const VertexShaders & _vertexShaders, const FragmentShader & _shader)
			: m_program(_vertexShaders.get(true, true), _shader.source(), _shader.writesDepth, _shader.usesImages)
		{
		}

		void activate() override {
			metal::state().setProgram(&m_program);
			gDP.changed |= CHANGED_COMBINE;
		}

	private:
		metal::Program m_program;
	};

	class ShadowMapShader : public SpecialShader<>
	{
	public:
		explicit ShadowMapShader(const VertexShaders & _vertexShaders)
			: SpecialShader(_vertexShaders, shadowMapShader())
		{
		}

		void activate() override {
			SpecialShader::activate();
			memcpy(specialConstants().color, &gDP.fogColor.r, sizeof(f32) * 4);
			metal::state().setBlending(u32(graphics::blend::SRC_ALPHA), u32(graphics::blend::ONE_MINUS_SRC_ALPHA));
			g_paletteTexture.update();
		}
	};

	class FXAAShader : public SpecialShader<>
	{
	public:
		explicit FXAAShader(const VertexShaders & _vertexShaders)
			: SpecialShader(_vertexShaders, fxaaShader())
		{
		}

		void activate() override {
			SpecialShader::activate();
			FrameBuffer * pBuffer = frameBufferList().findBuffer(FXAA_ViOrigin);
			if (pBuffer != nullptr && pBuffer->m_pTexture != nullptr) {
				specialConstants().textureSize[0] = static_cast<f32>(pBuffer->m_pTexture->realWidth);
				specialConstants().textureSize[1] = static_cast<f32>(pBuffer->m_pTexture->realHeight);
			}
		}
	};

	class TexrectDrawerShaderDraw : public SpecialShader<graphics::TexrectDrawerShaderProgram>
	{
	public:
		explicit TexrectDrawerShaderDraw(const VertexShaders & _vertexShaders)
			: SpecialShader(_vertexShaders, texrectDrawShader())
		{
		}

		void activate() override
		{
			SpecialShader::activate();
			specialConstants().primDepth = gDP.otherMode.depthSource == G_ZS_PRIM ? gDP.primDepth.z : 0.0f;
			specialConstants().enableAlphaTest = m_enableAlphaTest;
		}

		void setTextureSize(u32, u32) override
		{
			// The shader gets size from the texture.
			activate();
		}

		void setEnableAlphaTest(int _enable) override
		{
			m_enableAlphaTest = _enable;
			activate();
		}

	private:
		int m_enableAlphaTest = 0;
	};

	class GammaCorrectionShader : public SpecialShader<>
	{
	public:
		explicit GammaCorrectionShader(const VertexShaders & _vertexShaders)
			: SpecialShader(_vertexShaders, gammaCorrectionShader())
			, m_level((config.gammaCorrection.force != 0) ? config.gammaCorrection.level : 2.0f)
		{
		}

		void activate() override {
			SpecialShader::activate();
			specialConstants().gammaLevel = m_level;
		}

	private:
		f32 m_level;
	};

	class TextDrawerShader : public SpecialShader<graphics::TextDrawerShaderProgram>
	{
	public:
		explicit TextDrawerShader(const VertexShaders & _vertexShaders)
			: SpecialShader(_vertexShaders, textDrawerShader())
		{
			memcpy(m_color, config.font.colorf, sizeof(m_color));
		}

		void activate() override {
			SpecialShader::activate();
			memcpy(specialConstants().color, m_color, sizeof(m_color));
		}

		void setTextColor(float * _color) override {
			memcpy(m_color, _color, sizeof(m_color));
			memcpy(specialConstants().color, m_color, sizeof(m_color));
		}

	private:
		f32 m_color[4];
	};

	}

	/*---------------SpecialShadersFactory-------------*/

	SpecialShadersFactory::SpecialShadersFactory()
		: m_vertexShaders(new VertexShaders)
	{
	}

	SpecialShadersFactory::~SpecialShadersFactory()
	{
	}

	graphics::ShaderProgram * SpecialShadersFactory::createShadowMapShader() const
	{
		return new ShadowMapShader(*m_vertexShaders);
	}

	graphics::TexrectDrawerShaderProgram * SpecialShadersFactory::createTexrectDrawerDrawShader() const
	{
		return new TexrectDrawerShaderDraw(*m_vertexShaders);
	}

	graphics::ShaderProgram * SpecialShadersFactory::createTexrectDrawerClearShader() const
	{
		return new SpecialShader<>(*m_vertexShaders, texrectClearShader());
	}

	graphics::ShaderProgram * SpecialShadersFactory::createTexrectCopyShader() const
	{
		return new SpecialShader<>(*m_vertexShaders, texrectCopyShader());
	}

	graphics::ShaderProgram * SpecialShadersFactory::createGammaCorrectionShader() const
	{
		return new GammaCorrectionShader(*m_vertexShaders);
	}

	graphics::ShaderProgram * SpecialShadersFactory::createOrientationCorrectionShader() const
	{
		return new SpecialShader<>(*m_vertexShaders, orientationCorrectionShader());
	}

	graphics::ShaderProgram * SpecialShadersFactory::createFXAAShader() const
	{
		return new FXAAShader(*m_vertexShaders);
	}

	graphics::TextDrawerShaderProgram * SpecialShadersFactory::createTextDrawerShader() const
	{
		return new TextDrawerShader(*m_vertexShaders);
	}

}
