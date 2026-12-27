#pragma once
#include <vector>
#include <Graphics/ColorBufferReader.h>
#include <Graphics/Context.h>
#include "vulkan_Commands.h"

namespace vulkan {

	struct Texture;

	// Copy of a rectangle of a texture in memory, which is accessible for the CPU.
	class HostCopy
	{
	public:
		// Records the copy. Returns false when there is nothing to copy.
		bool copyFrom(Texture & _texture, s32 _x, s32 _y, u32 _width, u32 _height);
		bool isFilled() const { return m_submission != nullptr; }

		// Waits for the GPU. The data is valid until the next copy.
		const u8 * read();

		u32 bytesPerTexel() const { return m_bytesPerTexel; }
		VkFormat format() const { return m_format; }
		// The rectangle in the texture. It is clipped to the size of the texture.
		s32 x() const { return m_x; }
		s32 y() const { return m_y; }
		u32 width() const { return m_width; }
		u32 height() const { return m_height; }

	private:
		Vulkan::BufferHandle m_buffer;
		std::shared_ptr<Submission> m_submission;
		VkFormat m_format = VK_FORMAT_UNDEFINED;
		u32 m_bytesPerTexel = 0;
		s32 m_x = 0;
		s32 m_y = 0;
		u32 m_width = 0;
		u32 m_height = 0;
	};

	class PixelReadBuffer : public graphics::PixelReadBuffer
	{
	public:
		explicit PixelReadBuffer(size_t _sizeInBytes) : m_data(_sizeInBytes) {}

		void readPixels(s32 _x, s32 _y, u32 _width, u32 _height, graphics::Parameter _format, graphics::Parameter _type) override;
		void * getDataRange(u32 _offset, u32 _range) override;
		void closeReadBuffer() override {}
		void bind() override {}
		void unbind() override {}

	private:
		void _fetch();

		HostCopy m_copy;
		std::vector<u8> m_data;
		s32 m_x = 0;
		s32 m_y = 0;
		u32 m_width = 0;
		u32 m_height = 0;
		bool m_depth = false;
		bool m_pending = false;
	};

	class ColorBufferReader : public graphics::ColorBufferReader
	{
	public:
		explicit ColorBufferReader(CachedTexture * _pTexture);

		void cleanUp() override {}

	private:
		const u8 * _readPixels(const ReadColorBufferParams & _params, u32 & _heightOffset, u32 & _stride) override;

		static const u32 maxCopies = 3;
		HostCopy m_copies[maxCopies];
		u32 m_numCopies;
		u32 m_current = 0;
		std::vector<u8> m_converted;
	};
}
