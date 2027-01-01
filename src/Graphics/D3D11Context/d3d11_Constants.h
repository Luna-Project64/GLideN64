#pragma once
#include <cstddef>
#include <cstring>
#include <Graphics/NativeCommon/native_Constants.h>
#include "d3d11_Device.h"

namespace d3d11 {

	template<class T>
	class ConstantBuffer
	{
	public:
		bool init()
		{
			D3D11_BUFFER_DESC desc = {};
			desc.ByteWidth = sizeof(T);
			desc.Usage = D3D11_USAGE_DYNAMIC;
			desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
			m_valid = false;
			const HRESULT hr = device().dev()->CreateBuffer(&desc, nullptr, &m_buffer);
			if (FAILED(hr))
				logFailure("Creation of a constant buffer", hr);
			return SUCCEEDED(hr);
		}

		void destroy() { m_buffer.Reset(); m_valid = false; }

		void upload(const T & _data)
		{
			if (m_valid && memcmp(&_data, &m_uploaded, sizeof(T)) == 0)
				return;
			D3D11_MAPPED_SUBRESOURCE mapped;
			if (FAILED(device().ctx()->Map(m_buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
				return;
			memcpy(mapped.pData, &_data, sizeof(T));
			device().ctx()->Unmap(m_buffer.Get(), 0);
			memcpy(&m_uploaded, &_data, sizeof(T));
			m_valid = true;
		}

		ID3D11Buffer * buffer() const { return m_buffer.Get(); }

	private:
		T m_uploaded{};
		bool m_valid = false;
		ComPtr<ID3D11Buffer> m_buffer;
	};

	// Buffers for values of native::constants().
	class Constants
	{
	public:
		bool init();
		void destroy();

		// Sends changed values to the GPU.
		void upload();

		ConstantBuffer<native::TextureConstants> texture;
		ConstantBuffer<native::ColorConstants> colors;
		ConstantBuffer<native::ModeConstants> mode;
		ConstantBuffer<native::TargetConstants> target;
		ConstantBuffer<native::LightConstants> lights;
		ConstantBuffer<native::RectConstants> rect;
		ConstantBuffer<native::SpecialConstants> special;

		// Declarations of all constant buffers for a shader.
		static const char * hlsl();
	};

	Constants & constants();
}
