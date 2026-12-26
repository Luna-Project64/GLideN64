#pragma once
#include <vector>
#include <Graphics/ColorBufferReader.h>
#include <Graphics/Context.h>
#include "d3d11_Device.h"

namespace d3d11 {

	struct Texture;

	// Texture in memory, which is accessible for the CPU.
	class StagingTexture
	{
	public:
		// Copies a part of the texture. The copy has the same size and format as the texture.
		// Depth is always copied whole. Returns false if the copy failed.
		bool copyFrom(Texture & _texture, s32 _x, s32 _y, u32 _width, u32 _height);
		const u8 * map(u32 & _rowPitch);
		void unmap();
		bool isFilled() const { return m_filled; }
		DXGI_FORMAT format() const { return m_format; }
		u32 width() const { return m_width; }
		u32 height() const { return m_height; }

	private:
		ComPtr<ID3D11Texture2D> m_tex;
		DXGI_FORMAT m_format = DXGI_FORMAT_UNKNOWN;
		u32 m_width = 0;
		u32 m_height = 0;
		bool m_filled = false;
		bool m_mapped = false;
	};

	// Texture of the framebuffer, which is bound for reading.
	Texture * readTexture(bool _depth);

	class PixelReadBufferD3D11 : public graphics::PixelReadBuffer
	{
	public:
		explicit PixelReadBufferD3D11(size_t _sizeInBytes) : m_data(_sizeInBytes) {}

		void readPixels(s32 _x, s32 _y, u32 _width, u32 _height, graphics::Parameter _format, graphics::Parameter _type) override;
		void * getDataRange(u32 _offset, u32 _range) override;
		void closeReadBuffer() override {}
		void bind() override {}
		void unbind() override {}

	private:
		void _fetch();

		StagingTexture m_staging;
		std::vector<u8> m_data;
		s32 m_x = 0;
		s32 m_y = 0;
		u32 m_width = 0;
		u32 m_height = 0;
		bool m_depth = false;
		bool m_pending = false;
	};

	class ColorBufferReaderD3D11 : public graphics::ColorBufferReader
	{
	public:
		explicit ColorBufferReaderD3D11(CachedTexture * _pTexture);

		void cleanUp() override;

	private:
		const u8 * _readPixels(const ReadColorBufferParams & _params, u32 & _heightOffset, u32 & _stride) override;

		static const u32 maxBuffers = 3;
		StagingTexture m_buffers[maxBuffers];
		u32 m_numBuffers;
		u32 m_current = 0;
		StagingTexture * m_mapped = nullptr;
		std::vector<u8> m_converted;
	};
}
