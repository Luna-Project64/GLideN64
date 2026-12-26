#pragma once
#include <cstddef>
#include <cstring>
#include "d3d11_Device.h"

namespace d3d11 {

	/*
	Constants of all shaders. Each line of a structure is one register of 16 bytes,
	thus structures here and their HLSL declarations in d3d11_Constants.cpp have the same layout.
	*/

	// b0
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

	// b1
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

	// b2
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

	// b3
	struct TargetConstants
	{
		f32 screenScale[2]; f32 depthScale[2];
	};
	static_assert(sizeof(TargetConstants) == 16, "Wrong layout");

	// b4
	struct LightConstants
	{
		f32 direction[8][4];
		f32 color[8][4];
	};
	static_assert(sizeof(LightConstants) == 16 * 16, "Wrong layout");

	// b5
	struct RectConstants
	{
		f32 color[4];
	};
	static_assert(sizeof(RectConstants) == 16, "Wrong layout");

	// b6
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

	template<class T>
	class ConstantBuffer
	{
	public:
		T data{};

		bool init()
		{
			D3D11_BUFFER_DESC desc = {};
			desc.ByteWidth = sizeof(T);
			desc.Usage = D3D11_USAGE_DYNAMIC;
			desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
			data = T();
			m_valid = false;
			const HRESULT hr = device().dev()->CreateBuffer(&desc, nullptr, &m_buffer);
			if (FAILED(hr))
				logFailure("Creation of a constant buffer", hr);
			return SUCCEEDED(hr);
		}

		void destroy() { m_buffer.Reset(); m_valid = false; }

		void upload()
		{
			if (m_valid && memcmp(&data, &m_uploaded, sizeof(T)) == 0)
				return;
			D3D11_MAPPED_SUBRESOURCE mapped;
			if (FAILED(device().ctx()->Map(m_buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
				return;
			memcpy(mapped.pData, &data, sizeof(T));
			device().ctx()->Unmap(m_buffer.Get(), 0);
			memcpy(&m_uploaded, &data, sizeof(T));
			m_valid = true;
		}

		ID3D11Buffer * buffer() const { return m_buffer.Get(); }

	private:
		T m_uploaded{};
		bool m_valid = false;
		ComPtr<ID3D11Buffer> m_buffer;
	};

	class Constants
	{
	public:
		bool init();
		void destroy();

		// Sends changed values to the GPU.
		void upload();

		ConstantBuffer<TextureConstants> texture;
		ConstantBuffer<ColorConstants> colors;
		ConstantBuffer<ModeConstants> mode;
		ConstantBuffer<TargetConstants> target;
		ConstantBuffer<LightConstants> lights;
		ConstantBuffer<RectConstants> rect;
		ConstantBuffer<SpecialConstants> special;
		VertexConstants vertex;

		// Declarations of all constant buffers for a shader.
		static const char * hlsl();
	};

	Constants & constants();
}
