#include <Config.h>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "d3d11_Constants.h"
#include "d3d11_Drawer.h"
#include "d3d11_StateCache.h"

using namespace graphics;

namespace d3d11 {

static const u32 ringBufferSize = 4 * 1024 * 1024;

Drawer & drawer()
{
	static Drawer * instance = new Drawer;
	return *instance;
}

/*---------------RingBuffer-------------*/

bool Drawer::RingBuffer::init(UINT _bindFlags, u32 _size)
{
	size = _size;
	offset = 0;
	bindFlags = _bindFlags;
	D3D11_BUFFER_DESC desc = {};
	desc.ByteWidth = size;
	desc.Usage = D3D11_USAGE_DYNAMIC;
	desc.BindFlags = bindFlags;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	buffer.Reset();
	const HRESULT hr = device().dev()->CreateBuffer(&desc, nullptr, &buffer);
	if (FAILED(hr))
		logFailure("Creation of a vertex buffer", hr);
	return SUCCEEDED(hr);
}

void * Drawer::RingBuffer::map(u32 _size, u32 & _offset)
{
	if (_size > size && !init(bindFlags, _size * 2))
		return nullptr;
	D3D11_MAP mode = D3D11_MAP_WRITE_NO_OVERWRITE;
	if (offset == 0 || offset + _size > size) {
		mode = D3D11_MAP_WRITE_DISCARD;
		offset = 0;
	}
	D3D11_MAPPED_SUBRESOURCE mapped;
	const HRESULT hr = device().ctx()->Map(buffer.Get(), 0, mode, 0, &mapped);
	if (FAILED(hr)) {
		logFailure("Map of a vertex buffer", hr);
		return nullptr;
	}
	_offset = offset;
	offset += _size;
	return static_cast<u8 *>(mapped.pData) + _offset;
}

void Drawer::RingBuffer::unmap()
{
	device().ctx()->Unmap(buffer.Get(), 0);
}

/*---------------Drawer-------------*/

bool Drawer::init()
{
	invalidate();
	// Sizes are multiples of the vertex size, so the offset always starts at a whole vertex.
	return m_triangles.init(D3D11_BIND_VERTEX_BUFFER, ringBufferSize / sizeof(convert::TriVertex) * sizeof(convert::TriVertex)) &&
		m_rects.init(D3D11_BIND_VERTEX_BUFFER, ringBufferSize / 4) &&
		m_indices.init(D3D11_BIND_INDEX_BUFFER, ringBufferSize / 4);
}

void Drawer::destroy()
{
	m_triangles = RingBuffer();
	m_rects = RingBuffer();
	m_indices = RingBuffer();
	invalidate();
}

void Drawer::invalidate()
{
	m_setVertexBuffer = nullptr;
	m_setIndexBuffer = nullptr;
	m_setTopology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
}

void Drawer::_setVertexBuffer(const RingBuffer & _ring, u32 _stride)
{
	if (m_setVertexBuffer == _ring.buffer.Get())
		return;
	m_setVertexBuffer = _ring.buffer.Get();
	const UINT offset = 0;
	device().ctx()->IASetVertexBuffers(0, 1, &m_setVertexBuffer, &_stride, &offset);
}

void Drawer::_setTopology(D3D11_PRIMITIVE_TOPOLOGY _topology)
{
	if (m_setTopology == _topology)
		return;
	m_setTopology = _topology;
	device().ctx()->IASetPrimitiveTopology(_topology);
}

convert::TriangleParams Drawer::_triangleParams(const SPVertex & _first, bool _flatColors) const
{
	const native::VertexConstants & vertex = native::constants().vertex;
	convert::TriangleParams params;
	params.screenScaleX = vertex.screenScale[0];
	params.screenScaleY = vertex.screenScale[1];
	params.fogScale = vertex.fogScale;
	params.fogOffset = vertex.fogOffset;
	params.fogUsage = vertex.fogUsage;
	params.texturePersp = vertex.texturePersp;
	params.numLights = isHWLightingAllowed() ? static_cast<f32>(_first.HWLight) : 0.0f;
	params.clipNearPlane = state().getClampMode() == ClampMode::NoNearPlaneClipping;
	params.flatColors = _flatColors;
	params.targetIsWindow = state().isTargetWindow();
	return params;
}

bool Drawer::_uploadTriangles(const SPVertex * _vertices, u32 _count, bool _flatColors, u32 & _firstVertex)
{
	const convert::TriangleParams params = _triangleParams(_vertices[0], _flatColors);
	u32 offset = 0;
	auto * dst = static_cast<convert::TriVertex *>(m_triangles.map(_count * sizeof(convert::TriVertex), offset));
	if (dst == nullptr)
		return false;
	for (u32 i = 0; i < _count; ++i) {
		// Mapped memory is slow to read, so fill the vertex in a local variable.
		convert::TriVertex vertex;
		convert::convertTriangleVertex(_vertices[i], params, vertex);
		dst[i] = vertex;
	}
	m_triangles.unmap();
	_firstVertex = offset / sizeof(convert::TriVertex);
	return true;
}

static D3D11_PRIMITIVE_TOPOLOGY topology(u32 _mode)
{
	switch (_mode) {
	case GL_TRIANGLE_STRIP: return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
	case GL_LINES: return D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
	}
	return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
}

void Drawer::drawTriangles(const Context::DrawTriangleParameters & _params)
{
	if (_params.verticesCount == 0 || _params.vertices == nullptr)
		return;
	if (!state().apply(u32(_params.mode) != GL_LINES))
		return;
	constants().upload();

	u32 firstVertex = 0;
	if (!_uploadTriangles(_params.vertices, _params.verticesCount, _params.flatColors, firstVertex))
		return;
	_setVertexBuffer(m_triangles, sizeof(convert::TriVertex));
	_setTopology(topology(u32(_params.mode)));

	if (_params.elements == nullptr) {
		device().ctx()->Draw(_params.verticesCount, firstVertex);
		return;
	}

	const u32 size = _params.elementsCount * sizeof(u16);
	u32 offset = 0;
	void * dst = m_indices.map(size, offset);
	if (dst == nullptr)
		return;
	memcpy(dst, _params.elements, size);
	m_indices.unmap();
	if (m_setIndexBuffer != m_indices.buffer.Get()) {
		m_setIndexBuffer = m_indices.buffer.Get();
		device().ctx()->IASetIndexBuffer(m_setIndexBuffer, DXGI_FORMAT_R16_UINT, 0);
	}
	device().ctx()->DrawIndexed(_params.elementsCount, offset / sizeof(u16), firstVertex);
}

void Drawer::drawRects(const Context::DrawRectParameters & _params)
{
	if (_params.verticesCount == 0 || _params.vertices == nullptr || !state().apply(true))
		return;
	constants().upload();

	const bool targetIsWindow = state().isTargetWindow();
	u32 offset = 0;
	auto * dst = static_cast<convert::RectVertexNative *>(m_rects.map(_params.verticesCount * sizeof(convert::RectVertexNative), offset));
	if (dst == nullptr)
		return;
	for (u32 i = 0; i < _params.verticesCount; ++i) {
		convert::RectVertexNative vertex;
		convert::convertRectVertex(_params.vertices[i], targetIsWindow, vertex);
		dst[i] = vertex;
	}
	m_rects.unmap();
	_setVertexBuffer(m_rects, sizeof(convert::RectVertexNative));
	_setTopology(topology(u32(_params.mode)));
	device().ctx()->Draw(_params.verticesCount, offset / sizeof(convert::RectVertexNative));
}

void Drawer::drawLine(SPVertex * _vertices)
{
	if (!state().apply(false))
		return;
	constants().upload();
	u32 firstVertex = 0;
	if (!_uploadTriangles(_vertices, 2, false, firstVertex))
		return;
	_setVertexBuffer(m_triangles, sizeof(convert::TriVertex));
	_setTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
	device().ctx()->Draw(2, firstVertex);
}

}
