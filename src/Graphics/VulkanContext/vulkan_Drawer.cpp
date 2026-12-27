#include <cstddef>
#include <cstring>
#include <Config.h>
#include <gSP.h>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "vulkan_Drawer.h"
#include "vulkan_StateCache.h"

using namespace graphics;

namespace vulkan {

Drawer & drawer()
{
	static Drawer * instance = new Drawer;
	return *instance;
}

namespace {
	struct Vertex
	{
		f32 x, y, z, w;
		f32 r, g, b, a;
		f32 s, t;
		u32 modify;
		f32 numLights;
	};
}

static VkPrimitiveTopology topology(u32 _mode)
{
	switch (_mode) {
	case GL_TRIANGLE_STRIP: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
	case GL_LINES: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
	}
	return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
}

static void uploadVertices(Vulkan::CommandBuffer & _cmd, const SPVertex * _vertices, u32 _count, bool _flatColors)
{
	// Locations are those of the shader compiler.
	_cmd.set_vertex_attrib(0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, x));
	_cmd.set_vertex_attrib(1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, r));
	_cmd.set_vertex_attrib(2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, s));
	_cmd.set_vertex_attrib(3, 0, VK_FORMAT_R32_SFLOAT, offsetof(Vertex, numLights));
	_cmd.set_vertex_attrib(4, 0, VK_FORMAT_R8G8B8A8_SNORM, offsetof(Vertex, modify));

	static_assert(offsetof(SPVertex, modify) - offsetof(SPVertex, s) == offsetof(Vertex, modify) - offsetof(Vertex, s),
		"s, t and modify are copied together");
	const size_t colorOffset = _flatColors ? offsetof(SPVertex, flat_r) : offsetof(SPVertex, r);
	const f32 numLights = isHWLightingAllowed() ? static_cast<f32>(_vertices[0].HWLight) : 0.0f;
	Vertex * dst = static_cast<Vertex *>(_cmd.allocate_vertex_data(0, _count * sizeof(Vertex), sizeof(Vertex)));
	for (u32 i = 0; i < _count; ++i) {
		const SPVertex & src = _vertices[i];
		memcpy(&dst[i].x, &src.x, sizeof(f32) * 4);
		memcpy(&dst[i].r, reinterpret_cast<const u8 *>(&src) + colorOffset, sizeof(f32) * 4);
		memcpy(&dst[i].s, &src.s, sizeof(f32) * 2 + sizeof(u32));
		dst[i].numLights = numLights;
	}
}

void Drawer::drawTriangles(const Context::DrawTriangleParameters & _params)
{
	if (_params.verticesCount == 0 || _params.vertices == nullptr)
		return;
	Vulkan::CommandBuffer * cmd = state().apply(topology(u32(_params.mode)));
	if (cmd == nullptr)
		return;
	uploadVertices(*cmd, _params.vertices, _params.verticesCount, _params.flatColors);
	if (_params.elements == nullptr) {
		cmd->draw(_params.verticesCount);
		return;
	}
	const size_t size = _params.elementsCount * sizeof(u16);
	if (size == 0)
		return;
	memcpy(cmd->allocate_index_data(size, VK_INDEX_TYPE_UINT16), _params.elements, size);
	cmd->draw_indexed(_params.elementsCount);
}

void Drawer::drawRects(const Context::DrawRectParameters & _params)
{
	if (_params.verticesCount == 0 || _params.vertices == nullptr)
		return;
	Vulkan::CommandBuffer * cmd = state().apply(topology(u32(_params.mode)));
	if (cmd == nullptr)
		return;
	cmd->set_vertex_attrib(0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(RectVertex, x));
	cmd->set_vertex_attrib(1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(RectVertex, s0));
	cmd->set_vertex_attrib(2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(RectVertex, s1));
	const size_t size = _params.verticesCount * sizeof(RectVertex);
	memcpy(cmd->allocate_vertex_data(0, size, sizeof(RectVertex)), _params.vertices, size);
	cmd->draw(_params.verticesCount);
}

void Drawer::drawLine(SPVertex * _vertices)
{
	Vulkan::CommandBuffer * cmd = state().apply(VK_PRIMITIVE_TOPOLOGY_LINE_LIST);
	if (cmd == nullptr)
		return;
	uploadVertices(*cmd, _vertices, 2, false);
	cmd->draw(2);
}

}
