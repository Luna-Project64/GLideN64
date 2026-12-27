#include <algorithm>
#include <cstring>
#include <Config.h>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "vulkan_Blit.h"
#include "vulkan_Readback.h"
#include "vulkan_Resources.h"
#include "vulkan_StateCache.h"

using namespace graphics;

namespace vulkan {

/*---------------HostCopy-------------*/

bool HostCopy::copyFrom(Texture & _texture, s32 _x, s32 _y, u32 _width, u32 _height)
{
	const s32 left = std::max(_x, 0);
	const s32 top = std::max(_y, 0);
	const s32 right = std::min(_x + static_cast<s32>(_width), static_cast<s32>(_texture.width));
	const s32 bottom = std::min(_y + static_cast<s32>(_height), static_cast<s32>(_texture.height));
	if (left >= right || top >= bottom)
		return false;
	Texture * src = blitter().resolved(_texture);
	if (src == nullptr)
		return false;

	const bool depth = src->kind == TextureKind::Depth;
	m_format = src->format;
	m_bytesPerTexel = Vulkan::TextureFormatLayout::format_block_size(m_format,
		depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT);
	m_x = left;
	m_y = top;
	m_width = static_cast<u32>(right - left);
	m_height = static_cast<u32>(bottom - top);

	const VkDeviceSize size = VkDeviceSize(m_width) * m_height * m_bytesPerTexel;
	if (!m_buffer || m_buffer->get_create_info().size < size) {
		Vulkan::BufferCreateInfo info;
		info.domain = Vulkan::BufferDomain::CachedHost;
		info.size = size;
		info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		m_buffer = device().dev().create_buffer(info);
		if (!m_buffer) {
			m_submission.reset();
			return false;
		}
	}

	Commands & cmds = commands();
	Vulkan::CommandBuffer & cmd = cmds.cmd();
	cmds.use(cmd, *src, Usage::TransferSrc);
	const VkImageSubresourceLayers layers = {
		VkImageAspectFlags(depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 0, 1
	};
	// The previous copy may be still in progress.
	cmd.buffer_barrier(*m_buffer, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
	cmd.copy_image_to_buffer(*m_buffer, *src->image, 0, { left, top, 0 }, { m_width, m_height, 1 }, 0, 0, layers);
	cmd.buffer_barrier(*m_buffer, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
	m_submission = cmds.current();
	return true;
}

const u8 * HostCopy::read()
{
	if (!m_submission)
		return nullptr;
	commands().wait(*m_submission);
	return static_cast<const u8 *>(device().dev().map_host_buffer(*m_buffer, Vulkan::MEMORY_ACCESS_READ_BIT));
}

/*---------------PixelReadBuffer-------------*/

void PixelReadBuffer::readPixels(s32 _x, s32 _y, u32 _width, u32 _height, Parameter _format, Parameter)
{
	m_depth = u32(_format) == GL_DEPTH_COMPONENT;
	m_x = _x;
	m_y = _y;
	m_width = _width;
	m_height = _height;
	const u32 buffer = state().readFramebuffer();
	Texture * texture = m_depth ? resources().depthOf(buffer) : resources().colorOf(buffer);
	m_pending = texture != nullptr && m_copy.copyFrom(*texture, _x, _y, _width, _height);
}

void PixelReadBuffer::_fetch()
{
	m_pending = false;
	const u8 * src = m_copy.read();
	if (src == nullptr)
		return;
	const u32 texel = m_copy.bytesPerTexel();
	const size_t pitch = size_t(m_width) * texel;
	if (m_data.size() < pitch * m_height)
		m_data.resize(pitch * m_height);
	for (u32 row = 0; row < m_copy.height(); ++row) {
		const u8 * srcRow = src + size_t(row) * m_copy.width() * texel;
		u8 * dstRow = m_data.data() + size_t(m_copy.y() - m_y + row) * pitch + size_t(m_copy.x() - m_x) * texel;
		if (m_copy.format() != VK_FORMAT_X8_D24_UNORM_PACK32) {
			memcpy(dstRow, srcRow, size_t(m_copy.width()) * texel);
			continue;
		}
		for (u32 i = 0; i < m_copy.width(); ++i) {
			u32 depth;
			memcpy(&depth, srcRow + i * 4, 4);
			const f32 value = static_cast<f32>(depth & 0x00FFFFFF) / 16777215.0f;
			memcpy(dstRow + i * 4, &value, 4);
		}
	}
}

void * PixelReadBuffer::getDataRange(u32 _offset, u32 _range)
{
	if (m_pending)
		_fetch();
	if (m_data.size() < size_t(_offset) + _range)
		m_data.resize(size_t(_offset) + _range);
	return m_data.data() + _offset;
}

/*---------------ColorBufferReader-------------*/

ColorBufferReader::ColorBufferReader(CachedTexture * _pTexture)
	: graphics::ColorBufferReader(_pTexture)
	, m_numCopies(std::min(std::max<u32>(config.frameBufferEmulation.copyToRDRAM, 1u), maxCopies))
{
}

const u8 * ColorBufferReader::_readPixels(const ReadColorBufferParams & _params, u32 & _heightOffset, u32 & _stride)
{
	Texture * texture = resources().colorOf(state().readFramebuffer());
	if (texture == nullptr || _params.x0 < 0 || _params.y0 < 0)
		return nullptr;
	if (!m_copies[m_current].copyFrom(*texture, _params.x0, _params.y0, m_pTexture->realWidth, _params.height))
		return nullptr;

	// With sync read what is just copied, otherwise read the oldest copy.
	if (!_params.sync) {
		m_current = (m_current + 1) % m_numCopies;
		if (!m_copies[m_current].isFilled())
			return nullptr;
	}

	HostCopy & copy = m_copies[m_current];
	const u8 * src = copy.read();
	if (src == nullptr)
		return nullptr;
	_heightOffset = 0;

	const u32 srcBytes = copy.bytesPerTexel();
	const u32 dstBytes = _params.colorFormatBytes;
	const s32 offsetX = _params.x0 - copy.x();
	const s32 offsetY = _params.y0 - copy.y();
	const size_t pitch = size_t(copy.width()) * srcBytes;
	const bool inside = offsetX >= 0 && offsetY >= 0 &&
		offsetX + _params.width <= copy.width() && offsetY + _params.height <= copy.height();
	if (inside && srcBytes == dstBytes) {
		_stride = copy.width();
		return src + size_t(offsetY) * pitch + size_t(offsetX) * srcBytes;
	}

	// The copy has other format than requested, or the requested area is too large.
	_stride = _params.width;
	m_converted.assign(size_t(_params.width) * _params.height * dstBytes, 0);
	for (u32 row = 0; row < _params.height; ++row) {
		const s32 y = offsetY + static_cast<s32>(row);
		if (y < 0 || y >= static_cast<s32>(copy.height()))
			continue;
		for (u32 column = 0; column < _params.width; ++column) {
			const s32 x = offsetX + static_cast<s32>(column);
			if (x < 0 || x >= static_cast<s32>(copy.width()))
				continue;
			u8 * dst = m_converted.data() + (size_t(row) * _params.width + column) * dstBytes;
			memcpy(dst, src + size_t(y) * pitch + size_t(x) * srcBytes, std::min(srcBytes, dstBytes));
			if (srcBytes == 1 && dstBytes == 4)
				dst[3] = 0xFF;
		}
	}
	return m_converted.data();
}

}
