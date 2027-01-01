#include <cstring>
#include <Config.h>
#include <Graphics/NativeCommon/native_Convert.h>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "metal_Drawer.h"
#include "metal_StateCache.h"

using namespace graphics;
using namespace native;

namespace metal {

static convert::TriangleParams triangleParams(const SPVertex & _first, bool _flatColors)
{
	const VertexConstants & vertex = constants().vertex;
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
	// The window texture has the same row order as other ones. It is turned by presentation.
	params.targetIsWindow = false;
	return params;
}

static MTL::PrimitiveType primitiveType(u32 _mode)
{
	switch (_mode) {
	case GL_TRIANGLE_STRIP: return MTL::PrimitiveTypeTriangleStrip;
	case GL_LINES: return MTL::PrimitiveTypeLine;
	}
	return MTL::PrimitiveTypeTriangle;
}

static bool uploadTriangles(MTL::RenderCommandEncoder * _encoder, const SPVertex * _vertices, u32 _count, bool _flatColors)
{
	const convert::TriangleParams params = triangleParams(_vertices[0], _flatColors);
	const Commands::Allocation memory = commands().allocate(_count * sizeof(convert::TriVertex), 16);
	if (memory.data == nullptr)
		return false;
	auto * dst = reinterpret_cast<convert::TriVertex *>(memory.data);
	for (u32 i = 0; i < _count; ++i) {
		// This memory is slow to read, so fill the vertex in a local variable.
		convert::TriVertex vertex;
		convert::convertTriangleVertex(_vertices[i], params, vertex);
		dst[i] = vertex;
	}
	_encoder->setVertexBuffer(memory.buffer, memory.offset, vertexBufferIndex);
	return true;
}

void drawTriangles(const Context::DrawTriangleParameters & _params)
{
	if (_params.verticesCount == 0 || _params.vertices == nullptr)
		return;
	MTL::RenderCommandEncoder * encoder = state().apply(u32(_params.mode) != GL_LINES);
	if (encoder == nullptr || !uploadTriangles(encoder, _params.vertices, _params.verticesCount, _params.flatColors))
		return;
	const MTL::PrimitiveType type = primitiveType(u32(_params.mode));
	if (_params.elements == nullptr) {
		encoder->drawPrimitives(type, NS::UInteger(0), NS::UInteger(_params.verticesCount));
		return;
	}
	if (_params.elementsCount == 0)
		return;
	const u32 size = _params.elementsCount * sizeof(u16);
	const Commands::Allocation indices = commands().allocate(size, 4);
	if (indices.data == nullptr)
		return;
	memcpy(indices.data, _params.elements, size);
	encoder->drawIndexedPrimitives(type, _params.elementsCount, MTL::IndexTypeUInt16, indices.buffer, indices.offset);
}

void drawRects(const Context::DrawRectParameters & _params)
{
	if (_params.verticesCount == 0 || _params.vertices == nullptr)
		return;
	MTL::RenderCommandEncoder * encoder = state().apply(true);
	if (encoder == nullptr)
		return;
	const Commands::Allocation memory = commands().allocate(_params.verticesCount * sizeof(convert::RectVertexNative), 16);
	if (memory.data == nullptr)
		return;
	auto * dst = reinterpret_cast<convert::RectVertexNative *>(memory.data);
	for (u32 i = 0; i < _params.verticesCount; ++i) {
		convert::RectVertexNative vertex;
		convert::convertRectVertex(_params.vertices[i], false, vertex);
		dst[i] = vertex;
	}
	encoder->setVertexBuffer(memory.buffer, memory.offset, vertexBufferIndex);
	encoder->drawPrimitives(primitiveType(u32(_params.mode)), NS::UInteger(0), NS::UInteger(_params.verticesCount));
}

void drawLine(const SPVertex * _vertices)
{
	MTL::RenderCommandEncoder * encoder = state().apply(false);
	if (encoder != nullptr && uploadTriangles(encoder, _vertices, 2, false))
		encoder->drawPrimitives(MTL::PrimitiveTypeLine, NS::UInteger(0), NS::UInteger(2));
}

}
