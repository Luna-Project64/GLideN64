#include <cstring>
#include <Config.h>
#include <DisplayWindow.h>
#include <FrameBuffer.h>
#include <GBI.h>
#include <gDP.h>
#include <gSP.h>
#include <N64.h>
#include <NoiseTexture.h>
#include <RSP.h>
#include <Textures.h>
#include "d3d11_Constants.h"
#include "d3d11_Convert.h"
#include "hlsl_CombinerProgramUniformFactory.h"

/*
Uniform groups of glsl_CombinerProgramUniformFactory.cpp, which write to the constant buffers.
There are no groups for samplers: HLSL binds textures to units in the shader code.
*/

namespace hlsl {

namespace {

template<class T, class U>
void set2(T (&_dst)[2], U _x, U _y)
{
	_dst[0] = static_cast<T>(_x);
	_dst[1] = static_cast<T>(_y);
}

void set4(s32 (&_dst)[4], s32 _x, s32 _y, s32 _z, s32 _w)
{
	_dst[0] = _x;
	_dst[1] = _y;
	_dst[2] = _z;
	_dst[3] = _w;
}

void setColor(f32 (&_dst)[4], const f32 * _src)
{
	memcpy(_dst, _src, sizeof(_dst));
}

class UFrameBufferInfo : public UniformGroup
{
public:
	void update() override
	{
		int nFbMonochromeMode0 = 0, nFbMonochromeMode1 = 0;
		int nFbFixedAlpha0 = 0, nFbFixedAlpha1 = 0;
		int nMSTex0Enabled = 0, nMSTex1Enabled = 0;
		TextureCache & cache = textureCache();
		if (cache.current[0] != nullptr && cache.current[0]->frameBufferTexture != CachedTexture::fbNone) {
			if (cache.current[0]->size == G_IM_SIZ_8b) {
				nFbMonochromeMode0 = 1;
				if (gDP.otherMode.imageRead == 0)
					nFbFixedAlpha0 = 1;
			} else if (gSP.textureTile[0]->size == G_IM_SIZ_16b && gSP.textureTile[0]->format == G_IM_FMT_IA) {
				nFbMonochromeMode0 = 2;
			} else if ((config.generalEmulation.hacks & hack_ZeldaMonochrome) != 0 &&
					   cache.current[0]->size == G_IM_SIZ_16b &&
					   gSP.textureTile[0]->size == G_IM_SIZ_8b &&
					   gSP.textureTile[0]->format == G_IM_FMT_CI) {
				// Zelda monochrome effect
				nFbMonochromeMode0 = 3;
				nFbMonochromeMode1 = 3;
			}

			nMSTex0Enabled = cache.current[0]->frameBufferTexture == CachedTexture::fbMultiSample ? 1 : 0;
		}
		if (cache.current[1] != nullptr && cache.current[1]->frameBufferTexture != CachedTexture::fbNone) {
			if (cache.current[1]->size == G_IM_SIZ_8b) {
				nFbMonochromeMode1 = 1;
				if (gDP.otherMode.imageRead == 0)
					nFbFixedAlpha1 = 1;
			}
			else if (gSP.textureTile[1]->size == G_IM_SIZ_16b && gSP.textureTile[1]->format == G_IM_FMT_IA)
				nFbMonochromeMode1 = 2;
			nMSTex1Enabled = cache.current[1]->frameBufferTexture == CachedTexture::fbMultiSample ? 1 : 0;
		}
		d3d11::TextureConstants & c = d3d11::constants().texture.data;
		set2(c.fbMonochrome, nFbMonochromeMode0, nFbMonochromeMode1);
		set2(c.fbFixedAlpha, nFbFixedAlpha0, nFbFixedAlpha1);
		set2(c.msTexEnabled, nMSTex0Enabled, nMSTex1Enabled);
		gDP.changed &= ~CHANGED_FB_TEXTURE;
	}
};

class UFog : public UniformGroup
{
public:
	void update() override
	{
		int nFogUsage = 0;
		if (!RSP.LLE) {
			nFogUsage = ((gSP.geometryMode & G_FOG) != 0) ? 1 : 0;
			if (GBI.getMicrocodeType() == F3DAM) {
				const s16 fogMode = ((gSP.geometryMode >> 13) & 9) + 0xFFF8;
				if (fogMode == 0)
					nFogUsage = 1;
				else if (fogMode > 0)
					nFogUsage = 2;
			}
			d3d11::constants().vertex.fogScale = gSP.fog.multiplierf;
			d3d11::constants().vertex.fogOffset = gSP.fog.offsetf;
		}
		d3d11::constants().vertex.fogUsage = nFogUsage;
		d3d11::constants().mode.data.fogUsage = nFogUsage;
	}
};

void setBlendMux1()
{
	set4(d3d11::constants().mode.data.blendMux1,
		gDP.otherMode.c1_m1a,
		gDP.otherMode.c1_m1b,
		gDP.otherMode.c1_m2a,
		gDP.otherMode.c1_m2b);
}

class UBlendMode1Cycle : public UniformGroup
{
public:
	void update() override
	{
		setBlendMux1();
		d3d11::constants().mode.data.forceBlendCycle1 = static_cast<s32>(gDP.otherMode.forceBlender);
	}
};

class UBlendMode2Cycle : public UniformGroup
{
public:
	void update() override
	{
		setBlendMux1();

		d3d11::ModeConstants & c = d3d11::constants().mode.data;
		set4(c.blendMux2,
			gDP.otherMode.c2_m1a,
			gDP.otherMode.c2_m1b,
			gDP.otherMode.c2_m2a,
			gDP.otherMode.c2_m2b);

		c.forceBlendCycle1 = 1;
		c.forceBlendCycle2 = static_cast<s32>(gDP.otherMode.forceBlender);

		// Modes, which shader blender can't emulate
		const u32 mode = _SHIFTR(gDP.otherMode.l, 16, 16);
		switch (mode) {
		case 0x0040:
			// Mia Hamm Soccer
			// clr_in * a_in + clr_mem * (1-a)
			// clr_in * a_in + clr_in * (1-a)
		case 0x0050:
			// A Bug's Life
			// clr_in * a_in + clr_mem * (1-a)
			// clr_in * a_in + clr_mem * (1-a)
			c.forceBlendCycle1 = 0;
			c.forceBlendCycle2 = 0;
			break;
		case 0x0150:
			// Tony Hawk
			// clr_in * a_in + clr_mem * (1-a)
			// clr_in * a_fog + clr_mem * (1-a_fog)
			if ((config.generalEmulation.hacks & hack_TonyHawk) != 0) {
				c.forceBlendCycle1 = 0;
				c.forceBlendCycle2 = 0;
			}
			break;
		}
	}
};

class UDitherMode : public UniformGroup
{
public:
	UDitherMode(bool _usesNoise)
	: m_usesNoise(_usesNoise)
	{
	}

	void update() override
	{
		const bool enabled = gDP.otherMode.cycleType < G_CYC_COPY;
		d3d11::ModeConstants & c = d3d11::constants().mode.data;
		c.alphaCompareMode = enabled ? gDP.otherMode.alphaCompare : 0;
		c.alphaDitherMode = enabled ? gDP.otherMode.alphaDither : 0;
		c.colorDitherMode = enabled ? gDP.otherMode.colorDither : 0;

		if (m_usesNoise || (enabled &&
			(gDP.otherMode.colorDither == G_CD_NOISE || gDP.otherMode.alphaDither == G_AD_NOISE || gDP.otherMode.alphaCompare == G_AC_DITHER)))
			g_noiseTexture.update();
	}

private:
	bool m_usesNoise;
};

class UScreenScale : public UniformGroup
{
public:
	void update() override
	{
		f32 (&screenScale)[2] = d3d11::constants().target.data.screenScale;
		if (dwnd().getDrawer().isTexrectDrawerMode()) {
			set2(screenScale, 1.0f, 1.0f);
			return;
		}

		FrameBuffer * pBuffer = frameBufferList().getCurrent();
		if (pBuffer == nullptr)
			set2(screenScale, dwnd().getScaleX(), dwnd().getScaleY());
		else
			set2(screenScale, pBuffer->m_scale, pBuffer->m_scale);
	}
};

class UMipmap : public UniformGroup
{
public:
	void update() override
	{
		d3d11::TextureConstants & c = d3d11::constants().texture.data;
		c.minLod = gDP.primColor.m;
		c.maxTile = gSP.texture.level;
		c.enableLod = (gDP.otherMode.textureLOD == G_TL_LOD) ? 1 : 0;
		c.textureDetail = gDP.otherMode.textureDetail;
	}
};

class UTexturePersp : public UniformGroup
{
public:
	void update() override
	{
		d3d11::constants().vertex.texturePersp =
			(RSP.LLE || GBI.isTexturePersp()) ? gDP.otherMode.texturePersp != 0 : true;
	}
};

class UTextureFetchMode : public UniformGroup
{
public:
	void update() override
	{
		d3d11::TextureConstants & c = d3d11::constants().texture.data;
		set2(c.textureFormat, gSP.textureTile[0]->format, gSP.textureTile[1]->format);
		c.textureConvert = gDP.otherMode.convert_one;
		if (gDP.otherMode.bi_lerp0 == 0 || gDP.otherMode.bi_lerp1 == 0)
			set4(c.convertParams, gDP.convert.k0, gDP.convert.k1, gDP.convert.k2, gDP.convert.k3);
	}
};

// The vertex shader needs this for all kinds of textured programs.
class UTextureFilterMode : public UniformGroup
{
public:
	UTextureFilterMode(bool _fetchMode)
	: m_fetchMode(_fetchMode)
	{
	}

	void update() override
	{
		d3d11::constants().texture.data.textureFilterMode = m_fetchMode ? gDP.otherMode.textureFilter : 0;
	}

private:
	bool m_fetchMode;
};

class UAlphaTestInfo : public UniformGroup
{
public:
	void update() override
	{
		d3d11::ModeConstants & c = d3d11::constants().mode.data;
		c.enableAlphaTest = 0;
		if (gDP.otherMode.cycleType != G_CYC_FILL && (gDP.otherMode.alphaCompare & G_AC_THRESHOLD) != 0) {
			c.enableAlphaTest = 1;
			if (gDP.otherMode.cycleType == G_CYC_COPY) {
				c.alphaCvgSel = 0;
				c.alphaTestValue = 0.5f;
			} else {
				c.alphaCvgSel = gDP.otherMode.alphaCvgSel;
				c.alphaTestValue = gDP.blendColor.a;
			}
		}
		c.cvgXAlpha = gDP.otherMode.cvgXAlpha;
	}
};

class UDepthScale : public UniformGroup
{
public:
	void update() override
	{
		f32 scale = 0.5f, offset = 0.5f;
		if (!RSP.LLE) {
			scale = gSP.viewport.vscale[2];
			offset = gSP.viewport.vtrans[2];
		}
		f32 (&depthScale)[2] = d3d11::constants().target.data.depthScale;
		d3d11::convert::convertDepthScale(scale, offset, depthScale[0], depthScale[1]);
	}
};

class UDepthInfo : public UniformGroup
{
public:
	void update() override
	{
		d3d11::ModeConstants & c = d3d11::constants().mode.data;
		FrameBuffer * pBuffer = frameBufferList().getCurrent();
		if (pBuffer == nullptr || pBuffer->m_pDepthBuffer == nullptr) {
			// Constants are shared, so values of the previous program must not stay here.
			c.enableDepth = c.enableDepthCompare = c.enableDepthUpdate = 0;
			return;
		}

		const bool nDepthEnabled = ((gSP.geometryMode & G_ZBUFFER) || gDP.otherMode.depthSource == G_ZS_PRIM) &&
									gDP.otherMode.cycleType <= G_CYC_2CYCLE;
		c.enableDepth = nDepthEnabled ? 1 : 0;
		c.enableDepthCompare = nDepthEnabled ? gDP.otherMode.depthCompare : 0;
		c.enableDepthUpdate = nDepthEnabled ? gDP.otherMode.depthUpdate : 0;
		c.depthMode = gDP.otherMode.depthMode;
		c.depthSource = gDP.otherMode.depthSource;
		if (gDP.otherMode.depthSource == G_ZS_PRIM) {
			c.deltaZ = gDP.primDepth.deltaZ;
			c.primDepth = gDP.primDepth.z;
		}
	}
};

class UDepthSource : public UniformGroup
{
public:
	void update() override
	{
		d3d11::ModeConstants & c = d3d11::constants().mode.data;
		c.depthSource = gDP.otherMode.depthSource;
		if (gDP.otherMode.depthSource == G_ZS_PRIM)
			c.primDepth = gDP.primDepth.z;
	}
};

class URenderTarget : public UniformGroup
{
public:
	void update() override
	{
		int renderTarget = 0;
		if (isCurrentColorImageDepthImage()) {
			renderTarget = isDepthCompareEnabled() ? 2 : 1;
		}
		d3d11::constants().mode.data.renderTarget = renderTarget;
	}
};

class UScreenCoordsScale : public UniformGroup
{
public:
	void update() override
	{
		f32 scaleX, scaleY;
		calcCoordsScales(frameBufferList().getCurrent(), scaleX, scaleY);
		set2(d3d11::constants().vertex.screenScale, 2.0f*scaleX, 2.0f*scaleY);
	}
};

class UColors : public UniformGroup
{
public:
	void update() override
	{
		d3d11::ColorConstants & c = d3d11::constants().colors.data;
		setColor(c.fog, &gDP.fogColor.r);
		setColor(c.center, &gDP.key.center.r);
		setColor(c.scale, &gDP.key.scale.r);
		setColor(c.blend, &gDP.blendColor.r);
		setColor(c.env, &gDP.envColor.r);
		setColor(c.prim, &gDP.primColor.r);
		c.primLod = gDP.primColor.l;
		c.k4 = _FIXED2FLOATCOLOR(gDP.convert.k4, 8 );
		c.k5 = _FIXED2FLOATCOLOR(gDP.convert.k5, 8 );
	}
};

class URectColor : public UniformGroup
{
public:
	void update() override
	{
		setColor(d3d11::constants().rect.data.color, &gDP.rectColor.r);
	}
};

class UTextureParams : public UniformGroup
{
public:
	UTextureParams(bool _useT0, bool _useT1)
	{
		m_useTile[0] = _useT0;
		m_useTile[1] = _useT1;
	}

	void update() override
	{
		d3d11::TextureConstants & c = d3d11::constants().texture.data;
		TextureCache & cache = textureCache();
		for (u32 t = 0; t < 2; ++t) {
			if (!m_useTile[t])
				continue;

			if (gSP.textureTile[t] != nullptr) {
				if (gSP.textureTile[t]->textureMode == TEXTUREMODE_BGIMAGE || gSP.textureTile[t]->textureMode == TEXTUREMODE_FRAMEBUFFER_BG)
					set2(c.texOffset[t], 0.0f, 0.0f);
				else {
					float fuls = gSP.textureTile[t]->fuls;
					float fult = gSP.textureTile[t]->fult;
					if (gSP.textureTile[t]->frameBufferAddress > 0) {
						FrameBuffer * pBuffer = frameBufferList().getBuffer(gSP.textureTile[t]->frameBufferAddress);
						if (pBuffer != nullptr) {
							if (gSP.textureTile[t]->masks > 0 && gSP.textureTile[t]->clamps == 0)
								fuls = float(gSP.textureTile[t]->uls % (1 << gSP.textureTile[t]->masks));
							if (gSP.textureTile[t]->maskt > 0 && gSP.textureTile[t]->clampt == 0)
								fult = float(gSP.textureTile[t]->ult % (1 << gSP.textureTile[t]->maskt));
						} else {
							gSP.textureTile[t]->frameBufferAddress = 0;
						}
					}
					set2(c.texOffset[t], fuls, fult);
				}
			}

			if (cache.current[t] != nullptr) {
				f32 shiftScaleS = 1.0f;
				f32 shiftScaleT = 1.0f;
				getTextureShiftScale(t, cache, shiftScaleS, shiftScaleT);
				set2(c.cacheShiftScale[t], shiftScaleS, shiftScaleT);
				set2(c.cacheScale[t], cache.current[t]->scaleS, cache.current[t]->scaleT);
				set2(c.cacheOffset[t], cache.current[t]->offsetS, cache.current[t]->offsetT);
			}
		}

		set2(c.texScale, gSP.texture.scales, gSP.texture.scalet);
	}

private:
	bool m_useTile[2];
};

class ULights : public UniformGroup
{
public:
	void update() override
	{
		d3d11::LightConstants & c = d3d11::constants().lights.data;
		for (u32 i = 0; i <= gSP.numLights && i < 8; ++i) {
			for (u32 j = 0; j < 3; ++j) {
				c.direction[i][j] = gSP.lights.xyz[i].vec()[j];
				c.color[i][j] = gSP.lights.rgb[i].vec()[j];
			}
		}
	}
};

}

/*---------------CombinerProgramUniformFactory-------------*/

void CombinerProgramUniformFactory::buildUniforms(const CombinerInputs & _inputs,
												  const CombinerKey & _key,
												  UniformGroups & _uniforms) const
{
	_uniforms.emplace_back(new UDepthScale);

	if (_inputs.usesTexture()) {
		_uniforms.emplace_back(new UFrameBufferInfo);

		const bool fetchMode = !_inputs.usesLOD() && _key.getCycleType() < G_CYC_COPY;
		if (_inputs.usesLOD())
			_uniforms.emplace_back(new UMipmap);
		else if (fetchMode)
			_uniforms.emplace_back(new UTextureFetchMode);
		_uniforms.emplace_back(new UTextureFilterMode(fetchMode));

		_uniforms.emplace_back(new UTexturePersp);

		if (!_key.isRectKey())
			_uniforms.emplace_back(new UTextureParams(_inputs.usesTile(0), _inputs.usesTile(1)));
	}

	_uniforms.emplace_back(new UFog);

	if (config.generalEmulation.enableLegacyBlending == 0) {
		switch (_key.getCycleType()) {
		case G_CYC_1CYCLE:
			_uniforms.emplace_back(new UBlendMode1Cycle);
			break;
		case G_CYC_2CYCLE:
			_uniforms.emplace_back(new UBlendMode2Cycle);
			break;
		}
	}

	_uniforms.emplace_back(new UDitherMode(_inputs.usesNoise()));

	_uniforms.emplace_back(new UScreenScale);

	_uniforms.emplace_back(new UAlphaTestInfo);

	if (config.frameBufferEmulation.N64DepthCompare != 0)
		_uniforms.emplace_back(new UDepthInfo);
	else
		_uniforms.emplace_back(new UDepthSource);

	if (DepthFragmentWrite || config.frameBufferEmulation.N64DepthCompare != 0)
		_uniforms.emplace_back(new URenderTarget);

	_uniforms.emplace_back(new UScreenCoordsScale);

	_uniforms.emplace_back(new UColors);

	if (_key.isRectKey())
		_uniforms.emplace_back(new URectColor);

	if (_inputs.usesHwLighting())
		_uniforms.emplace_back(new ULights);
}

}
