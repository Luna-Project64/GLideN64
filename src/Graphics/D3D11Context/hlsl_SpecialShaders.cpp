#include <cstring>
#include <string>
#include <Config.h>
#include <FrameBuffer.h>
#include <gDP.h>
#include <N64.h>
#include <PaletteTexture.h>
#include <Graphics/Parameters.h>
#include "d3d11_Constants.h"
#include "d3d11_StateCache.h"
#include "hlsl_CombinerProgramBuilder.h"
#include "hlsl_SpecialShaders.h"

extern uint32_t FXAA_ViOrigin;

namespace hlsl {

	namespace {

	/*---------------Pixel shaders-------------*/

	const char * textureHlsl =
		"Texture2D uTex0 : register(t0);\n"
		"SamplerState uSampler0 : register(s0);\n";

	const char * testColorHlsl =
		"static const float4 uTestColor = float4(4.0/255.0, 2.0/255.0, 1.0/255.0, 0.0);\n";

	std::string shadowMapShader()
	{
		const bool n64Depth = config.frameBufferEmulation.N64DepthCompare != 0;
		std::string shader =
			"Texture2D<uint> uZlutImage : register(t4);\n"
			"Texture2D<uint> uTlutImage : register(t5);\n";
		shader += n64Depth ?
			"RasterizerOrderedTexture2D<float> uDepthImageZ : register(u2);\n"
			:
			"Texture2D<float> uDepthImage : register(t0);\n";
		shader +=
			"float4 main(Interpolants i) : SV_Target0 {\n"
			"  int2 coord = int2(i.position.xy);\n";
		shader += n64Depth ?
			"  float bufZ = uDepthImageZ[coord];\n"
			:
			"  float bufZ = uDepthImage.Load(int3(coord, 0));\n";
		shader +=
			"  int iZ = bufZ > 0.999 ? 262143 : int(floor(bufZ*262143.0));\n"
			"  int y0 = clamp(iZ/512, 0, 511);\n"
			"  int x0 = iZ - 512*y0;\n"
			"  uint iN64z = uZlutImage.Load(int3(x0, y0, 0));\n"
			"  float n64z = saturate(float(iN64z)/65532.0);\n"
			"  int index = min(255, int(n64z*255.0));\n"
			"  uint iAlpha = uTlutImage.Load(int3(index, 0, 0));\n"
			"  return float4(uSpecialColor.rgb, float(iAlpha>>8)/255.0);\n"
			"}\n";
		return shader;
	}

	std::string texrectDrawShader()
	{
		std::string shader = textureHlsl;
		shader += testColorHlsl;

		// Texels, which were not drawn, must not affect the result.
		shader +=
			"float4 readTexel(float2 texCoord, float4 c) {\n"
			"  float4 color = uTex0.Sample(uSampler0, texCoord);\n"
			"  return color == uTestColor ? c : color;\n"
			"}\n"
			"float4 filterTex(float2 texCoord) {\n"
			"  float4 c = uTex0.Sample(uSampler0, texCoord);\n"
			"  if (all(c == uTestColor)) discard;\n"
			"  if (uSpecialEnableAlphaTest == 1 && !(c.a > 0.0)) discard;\n";
		if (config.texture.bilinearMode == BILINEAR_STANDARD || config.texture.bilinearMode == BILINEAR_3POINT) {
			// Original author of 3 point texture filtering: ArthurCarvalho
			// GLSL implementation: twinaphex, mupen64plus-libretro project.
			shader +=
				"  uint width, height;\n"
				"  uTex0.GetDimensions(width, height);\n"
				"  float2 texSize = float2(width, height);\n"
				"  float2 offset = frac(texCoord*texSize - 0.5);\n"
				"  offset -= step(1.0, offset.x + offset.y);\n"
				"  float4 p0q0 = readTexel(texCoord - offset/texSize, c);\n"
				"  float4 p1q0 = readTexel(texCoord - float2(offset.x - sign(offset.x), offset.y)/texSize, c);\n"
				"  float4 p0q1 = readTexel(texCoord - float2(offset.x, offset.y - sign(offset.y))/texSize, c);\n";
			if (config.texture.bilinearMode == BILINEAR_STANDARD)
				shader +=
					"  float4 p1q1 = readTexel(texCoord - (offset - sign(offset))/texSize, c);\n"
					"  float2 interpolationFactor = abs(offset);\n"
					"  float4 pInterp_q0 = lerp(p0q0, p1q0, interpolationFactor.x);\n"
					"  float4 pInterp_q1 = lerp(p0q1, p1q1, interpolationFactor.x);\n"
					"  return lerp(pInterp_q0, pInterp_q1, interpolationFactor.y);\n";
			else
				shader +=
					"  return p0q0 + abs(offset.x)*(p1q0-p0q0) + abs(offset.y)*(p0q1-p0q0);\n";
		} else {
			shader +=
				"  return c;\n";
		}
		shader += "}\n";

		if (DepthFragmentWrite && config.frameBufferEmulation.N64DepthCompare == 0)
			shader +=
				"void main(Interpolants i, out float4 color : SV_Target0, out float depth : SV_Depth) {\n"
				"  color = filterTex(i.texCoord0);\n"
				"  depth = uSpecialPrimDepth;\n"
				"}\n";
		else
			shader +=
				"float4 main(Interpolants i) : SV_Target0 {\n"
				"  return filterTex(i.texCoord0);\n"
				"}\n";
		return shader;
	}

	std::string texrectClearShader()
	{
		return std::string(testColorHlsl) +
			"float4 main(Interpolants i) : SV_Target0 {\n"
			"  return uTestColor;\n"
			"}\n";
	}

	std::string texrectCopyShader()
	{
		return std::string(textureHlsl) +
			"float4 main(Interpolants i) : SV_Target0 {\n"
			"  return uTex0.Sample(uSampler0, i.texCoord0);\n"
			"}\n";
	}

	std::string gammaCorrectionShader()
	{
		return std::string(textureHlsl) +
			"float4 main(Interpolants i) : SV_Target0 {\n"
			"  float4 color = uTex0.Sample(uSampler0, i.texCoord0);\n"
			"  color.rgb = pow(abs(color.rgb), 1.0/uGammaCorrectionLevel);\n"
			"  return color;\n"
			"}\n";
	}

	std::string orientationCorrectionShader()
	{
		return std::string(textureHlsl) +
			"float4 main(Interpolants i) : SV_Target0 {\n"
			"  return uTex0.Sample(uSampler0, 1.0 - i.texCoord0);\n"
			"}\n";
	}

	std::string textDrawerShader()
	{
		return std::string(textureHlsl) +
			"float4 main(Interpolants i) : SV_Target0 {\n"
			"  return pow(abs(uTex0.Sample(uSampler0, i.texCoord0).r), 1.0/1.8)*uSpecialColor;\n"
			"}\n";
	}

	// Port of the shader from glsl_FXAA.cpp. Authors and license are listed there.
	std::string fxaaShader()
	{
		return std::string(textureHlsl) +
			"#define FXAA_REDUCE_MIN (1.0/128.0)\n"
			"#define FXAA_REDUCE_MUL (1.0/8.0)\n"
			"#define FXAA_SPAN_MAX 8.0\n"
			"float4 main(Interpolants i) : SV_Target0 {\n"
			"  float2 inverseVP = 1.0/uSpecialTextureSize;\n"
			"  float2 uv = i.texCoord0;\n"
			"  float3 rgbNW = uTex0.Sample(uSampler0, uv + float2(-1.0, -1.0)*inverseVP).xyz;\n"
			"  float3 rgbNE = uTex0.Sample(uSampler0, uv + float2(1.0, -1.0)*inverseVP).xyz;\n"
			"  float3 rgbSW = uTex0.Sample(uSampler0, uv + float2(-1.0, 1.0)*inverseVP).xyz;\n"
			"  float3 rgbSE = uTex0.Sample(uSampler0, uv + float2(1.0, 1.0)*inverseVP).xyz;\n"
			"  float4 texColor = uTex0.Sample(uSampler0, uv);\n"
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
			"    uTex0.Sample(uSampler0, uv + dir*(1.0/3.0 - 0.5)).xyz +\n"
			"    uTex0.Sample(uSampler0, uv + dir*(2.0/3.0 - 0.5)).xyz);\n"
			"  float3 rgbB = rgbA*0.5 + 0.25*(\n"
			"    uTex0.Sample(uSampler0, uv + dir*-0.5).xyz +\n"
			"    uTex0.Sample(uSampler0, uv + dir*0.5).xyz);\n"
			"  float lumaB = dot(rgbB, luma);\n"
			"  return float4(lumaB < lumaMin || lumaB > lumaMax ? rgbA : rgbB, texColor.a);\n"
			"}\n";
	}

	/*---------------SpecialShader-------------*/

	d3d11::SpecialConstants & specialConstants()
	{
		return d3d11::constants().special.data;
	}

	template<class Base = graphics::ShaderProgram>
	class SpecialShader : public Base
	{
	public:
		SpecialShader(const VertexShaders & _vertexShaders, const std::string & _pixelShader)
			: m_vertexShader(_vertexShaders.get(true, true))
		{
			const std::string source = std::string(d3d11::Constants::hlsl()) + CombinerProgramBuilder::interpolants() + _pixelShader;
			if (d3d11::ComPtr<ID3DBlob> code = d3d11::device().compile(source, "ps_5_0")) {
				const HRESULT hr = d3d11::device().dev()->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(),
					nullptr, &m_pixelShader);
				if (FAILED(hr))
					d3d11::logFailure("CreatePixelShader", hr);
			}
			m_program.vs = m_vertexShader.vs.Get();
			m_program.layout = m_vertexShader.layout.Get();
			m_program.ps = m_pixelShader.Get();
		}

		~SpecialShader()
		{
			if (d3d11::state().program() == &m_program)
				d3d11::state().setProgram(nullptr);
		}

		void activate() override {
			d3d11::state().setProgram(&m_program);
			gDP.changed |= CHANGED_COMBINE;
		}

	private:
		VertexShaders::Shader m_vertexShader;
		d3d11::ComPtr<ID3D11PixelShader> m_pixelShader;
		d3d11::GpuProgram m_program;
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
			d3d11::state().setBlending(u32(graphics::blend::SRC_ALPHA), u32(graphics::blend::ONE_MINUS_SRC_ALPHA));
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
