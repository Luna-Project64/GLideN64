#pragma once
#include <Graphics/Context.h>
#include "d3d11_Convert.h"
#include "d3d11_Device.h"

namespace d3d11 {

	// Converts vertices and draws them.
	class Drawer
	{
	public:
		bool init();
		void destroy();

		void drawTriangles(const graphics::Context::DrawTriangleParameters & _params);
		void drawRects(const graphics::Context::DrawRectParameters & _params);
		void drawLine(SPVertex * _vertices);

		// Buffers were changed outside of this class.
		void invalidate();

	private:
		// Buffer, which is filled part by part and is renamed by the driver when it is full.
		struct RingBuffer
		{
			ComPtr<ID3D11Buffer> buffer;
			u32 size = 0;
			u32 offset = 0;
			UINT bindFlags = 0;

			bool init(UINT _bindFlags, u32 _size);
			void * map(u32 _size, u32 & _offset);
			void unmap();
		};

		convert::TriangleParams _triangleParams(const SPVertex & _first, bool _flatColors) const;
		bool _uploadTriangles(const SPVertex * _vertices, u32 _count, bool _flatColors, u32 & _firstVertex);
		void _setVertexBuffer(const RingBuffer & _ring, u32 _stride);
		void _setTopology(D3D11_PRIMITIVE_TOPOLOGY _topology);

		RingBuffer m_triangles;
		RingBuffer m_rects;
		RingBuffer m_indices;
		ID3D11Buffer * m_setVertexBuffer = nullptr;
		ID3D11Buffer * m_setIndexBuffer = nullptr;
		D3D11_PRIMITIVE_TOPOLOGY m_setTopology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
	};

	Drawer & drawer();
}
