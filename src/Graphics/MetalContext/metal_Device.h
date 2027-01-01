#pragma once
#include <string>
#include <Types.h>
#include <windows/GLideN64_windows.h>
#include <dows_metal.h>
#include "metal_Api.h"

namespace metal {

	struct Texture;

	// Device, queue and the layer of the window.
	class Device
	{
	public:
		// The window must exist until destroy().
		bool create(HWND _hWnd, u32 _width, u32 _height, bool _vsync);
		void destroy();
		bool isCreated() const { return m_queue.get() != nullptr; }

		MTL::Device * dev() const { return m_device.get(); }
		MTL::CommandQueue * queue() const { return m_queue.get(); }

		// Size of the picture in the window.
		void resize(u32 _width, u32 _height);

		// Shows the picture. Submits all commands.
		void present(Texture & _picture);

		// Compiles MSL code. Errors are in the log.
		Ptr<MTL::Library> compile(const std::string & _source) const;
		static Ptr<MTL::Function> function(const Ptr<MTL::Library> & _library, const char * _name);

		// Creates a pipeline, errors are in the log. Reflection is valid until the end of the current AutoreleaseScope.
		Ptr<MTL::RenderPipelineState> createPipeline(const MTL::RenderPipelineDescriptor * _desc,
			MTL::RenderPipelineReflection ** _reflection = nullptr) const;

		// The nearest supported number of samples, which is not greater than requested.
		u32 supportedSamples(u32 _requested) const;

	private:
		HWND m_hWnd = nullptr;
		dows_metal_surface * m_surface = nullptr;
		Ptr<CA::MetalLayer> m_layer;
		Ptr<MTL::Device> m_device;
		Ptr<MTL::CommandQueue> m_queue;
		Ptr<MTL::RenderPipelineState> m_presentPipeline;
	};

	Device & device();
}
