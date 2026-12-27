#pragma once
#include <Graphics/Context.h>

namespace vulkan {

	class Drawer
	{
	public:
		void drawTriangles(const graphics::Context::DrawTriangleParameters & _params);
		void drawRects(const graphics::Context::DrawRectParameters & _params);
		void drawLine(SPVertex * _vertices);
	};

	Drawer & drawer();
}
