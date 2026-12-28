#include <algorithm>
#include <Config.h>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "d3d11_Blit.h"
#include "d3d11_Readback.h"
#include "d3d11_Resources.h"
#include "d3d11_StateCache.h"

using namespace graphics;

namespace d3d11 {

Texture * readTexture(bool _depth)
{
	const Framebuffer * fbo = resources().framebuffer(state().readFramebuffer());
	if (fbo == nullptr)
		return nullptr;
	Texture * texture = resources().texture(_depth ? fbo->depth : fbo->color);
	if (texture == nullptr || !texture->tex)
		return nullptr;
	resources().flushDepth(*texture);
	return texture;
}

/*---------------StagingTexture-------------*/

bool StagingTexture::copyFrom(Texture & _texture, s32 _x, s32 _y, u32 _width, u32 _height)
{
	unmap();
	Texture * src = blitter().resolved(_texture);
	if (src == nullptr)
		return false;

	if (!m_tex || m_format != src->format || m_width != src->width || m_height != src->height) {
		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = src->width;
		desc.Height = src->height;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = src->format;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_STAGING;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		m_tex.Reset();
		m_filled = false;
		const HRESULT hr = device().dev()->CreateTexture2D(&desc, nullptr, &m_tex);
		if (FAILED(hr)) {
			logFailure("Creation of a staging texture", hr);
			return false;
		}
		m_format = src->format;
		m_width = src->width;
		m_height = src->height;
	}

	if (src->kind == TextureKind::Depth) {
		device().ctx()->CopySubresourceRegion(m_tex.Get(), 0, 0, 0, 0, src->tex.Get(), 0, nullptr);
	} else {
		const s32 right = std::min(_x + static_cast<s32>(_width), static_cast<s32>(m_width));
		const s32 bottom = std::min(_y + static_cast<s32>(_height), static_cast<s32>(m_height));
		const s32 left = std::max(_x, 0);
		const s32 top = std::max(_y, 0);
		if (left >= right || top >= bottom)
			return false;
		const D3D11_BOX box = { UINT(left), UINT(top), 0, UINT(right), UINT(bottom), 1 };
		device().ctx()->CopySubresourceRegion(m_tex.Get(), 0, left, top, 0, src->tex.Get(), 0, &box);
	}
	m_filled = true;
	return true;
}

const u8 * StagingTexture::map(u32 & _rowPitch)
{
	if (!m_tex || m_mapped)
		return nullptr;
	D3D11_MAPPED_SUBRESOURCE mapped;
	const HRESULT hr = device().ctx()->Map(m_tex.Get(), 0, D3D11_MAP_READ, 0, &mapped);
	if (FAILED(hr)) {
		logFailure("Map of a staging texture", hr);
		return nullptr;
	}
	m_mapped = true;
	_rowPitch = mapped.RowPitch;
	return static_cast<const u8 *>(mapped.pData);
}

void StagingTexture::unmap()
{
	if (!m_mapped)
		return;
	device().ctx()->Unmap(m_tex.Get(), 0);
	m_mapped = false;
}

/*---------------PixelReadBufferD3D11-------------*/

void PixelReadBufferD3D11::readPixels(s32 _x, s32 _y, u32 _width, u32 _height, Parameter _format, Parameter)
{
	m_depth = u32(_format) == GL_DEPTH_COMPONENT;
	m_x = _x;
	m_y = _y;
	m_width = _width;
	m_height = _height;
	Texture * texture = readTexture(m_depth);
	m_pending = texture != nullptr && m_staging.copyFrom(*texture, _x, _y, _width, _height);
}

void PixelReadBufferD3D11::_fetch()
{
	m_pending = false;
	u32 pitch = 0;
	const u8 * src = m_staging.map(pitch);
	if (src == nullptr)
		return;
	const u32 texel = m_depth || m_staging.format() != DXGI_FORMAT_R8_UNORM ? 4 : 1;
	const size_t dstPitch = size_t(m_width) * texel;
	if (m_data.size() < dstPitch * m_height)
		m_data.resize(dstPitch * m_height);
	const u32 rows = std::min(m_height, m_staging.height() - std::min<u32>(m_y, m_staging.height()));
	const u32 columns = std::min(m_width, m_staging.width() - std::min<u32>(m_x, m_staging.width()));
	for (u32 row = 0; row < rows; ++row) {
		const u8 * srcRow = src + size_t(m_y + row) * pitch + size_t(m_x) * texel;
		u8 * dstRow = m_data.data() + row * dstPitch;
		if (m_depth) {
			const u32 * srcDepth = reinterpret_cast<const u32 *>(srcRow);
			f32 * dstDepth = reinterpret_cast<f32 *>(dstRow);
			for (u32 i = 0; i < columns; ++i)
				dstDepth[i] = convert::depth24ToFloat(srcDepth[i]);
		} else {
			memcpy(dstRow, srcRow, size_t(columns) * texel);
		}
	}
	m_staging.unmap();
}

void * PixelReadBufferD3D11::getDataRange(u32 _offset, u32 _range)
{
	if (m_pending)
		_fetch();
	if (m_data.size() < size_t(_offset) + _range)
		m_data.resize(size_t(_offset) + _range);
	return m_data.data() + _offset;
}

/*---------------ColorBufferReaderD3D11-------------*/

ColorBufferReaderD3D11::ColorBufferReaderD3D11(CachedTexture * _pTexture)
	: ColorBufferReader(_pTexture)
	, m_numBuffers(std::min(std::max<u32>(config.frameBufferEmulation.copyToRDRAM, 1u), maxBuffers))
{
}

const u8 * ColorBufferReaderD3D11::_readPixels(const ReadColorBufferParams & _params, u32 & _heightOffset, u32 & _stride)
{
	Texture * texture = readTexture(false);
	if (texture == nullptr || _params.x0 < 0 || _params.y0 < 0)
		return nullptr;
	if (!m_buffers[m_current].copyFrom(*texture, _params.x0, _params.y0, m_pTexture->realWidth, _params.height))
		return nullptr;

	// With sync read what is just copied, otherwise read the oldest copy.
	if (!_params.sync) {
		m_current = (m_current + 1) % m_numBuffers;
		if (!m_buffers[m_current].isFilled())
			return nullptr;
	}

	StagingTexture & staging = m_buffers[m_current];
	u32 pitch = 0;
	const u8 * src = staging.map(pitch);
	if (src == nullptr)
		return nullptr;
	m_mapped = &staging;
	_heightOffset = 0;

	const u32 srcBytes = staging.format() == DXGI_FORMAT_R8_UNORM ? 1 : 4;
	if (srcBytes == _params.colorFormatBytes && _params.y0 + _params.height <= staging.height()) {
		_stride = pitch / srcBytes;
		return src + size_t(_params.y0) * pitch + size_t(_params.x0) * srcBytes;
	}

	// The buffer has other format than requested, or the requested area is too large.
	const u32 dstBytes = _params.colorFormatBytes;
	_stride = _params.width;
	m_converted.assign(size_t(_params.width) * _params.height * dstBytes, 0);
	for (u32 row = 0; row < _params.height && _params.y0 + row < staging.height(); ++row) {
		const u8 * srcRow = src + size_t(_params.y0 + row) * pitch;
		u8 * dstRow = m_converted.data() + size_t(row) * _params.width * dstBytes;
		for (u32 i = 0; i < _params.width && _params.x0 + i < staging.width(); ++i) {
			const u8 * srcTexel = srcRow + size_t(_params.x0 + i) * srcBytes;
			u8 * dstTexel = dstRow + size_t(i) * dstBytes;
			memcpy(dstTexel, srcTexel, std::min(srcBytes, dstBytes));
			if (srcBytes == 1 && dstBytes == 4)
				dstTexel[3] = 0xFF;
		}
	}
	return m_converted.data();
}

void ColorBufferReaderD3D11::cleanUp()
{
	if (m_mapped != nullptr)
		m_mapped->unmap();
	m_mapped = nullptr;
}

}
