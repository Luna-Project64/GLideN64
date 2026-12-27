#pragma once
#include <string>
#include <vector>
#include <Graphics/OpenGLContext/opengl_GLInfo.h>
#include <Graphics/OpenGLContext/GLSL/glsl_Program.h>
#include "vulkan_Device.h"
#include "vulkan_Resources.h"
#include "vulkan_ShaderCompiler.h"

namespace vulkan {

	// Program with an interface of OpenGL: uniforms are kept until they are changed.
	class Program : public glsl::Program
	{
	public:
		struct Sampler
		{
			std::string name;
			u32 binding;
			u32 unit;
			DummyKind kind;
		};

		struct Image
		{
			u32 binding;
			u32 unit;
		};

		// Returns nullptr when the code is not valid.
		static std::unique_ptr<Program> create(const Spirv & _vertex, const Spirv & _fragment);
		~Program();

		void use() override;
		void unuse() override;
		int locateUniform(const char * _name) override;
		void setUniform(int _location, const int * _values, int _count) override;
		void setUniform(int _location, const float * _values, int _count) override;
		bool getBinary(std::vector<char> & _buffer) override;

		Vulkan::Program * handle() const { return m_program; }
		const std::vector<Sampler> & samplers() const { return m_samplers; }
		const std::vector<Image> & images() const { return m_images; }

		// Makes uniforms visible to the next draw call. _rebind is set,
		// when the command buffer doesn't have uniforms of this program.
		void uploadUniforms(Vulkan::CommandBuffer & _cmd, bool _rebind, bool _clipNearPlane);

	private:
		struct Uniform
		{
			std::string name;
			s32 offset[2] = { -1, -1 };	// for each shader stage
			u32 stride[2] = {};			// between elements of an array
			u32 size[2] = {};
		};

		Program() = default;
		bool _reflect(ShaderStage _stage, const Spirv & _code);
		void _write(int _location, const void * _values, int _count);

		Vulkan::Program * m_program = nullptr;
		Spirv m_code[2];
		std::vector<u8> m_blocks[2];
		std::vector<Uniform> m_uniforms;
		// Locations given to the core. A sampler has a location above samplerLocation.
		std::vector<std::pair<u32, u32>> m_locations;
		std::vector<Sampler> m_samplers;
		std::vector<Image> m_images;
		int m_clipLocation = -1;
		int m_clipNearPlane = -1;
		bool m_dirty[2] = { true, true };
	};

	class ProgramFactory : public glsl::ProgramFactory
	{
	public:
		std::unique_ptr<glsl::VertexShader> createVertexShader(const std::string & _source) override;

		std::unique_ptr<glsl::Program> createProgram(const glsl::VertexShader & _vertexShader,
			const std::string & _fragmentSource, const glsl::ProgramParams & _params) override;

		std::unique_ptr<glsl::Program> loadProgram(std::istream & _is, const glsl::ProgramParams & _params) override;

		const char * getStorageName() const override { return "Vulkan"; }
		std::vector<std::string> getStorageVersions() const override;
		bool isError() const override { return false; }
	};

	// Describes the device in terms of OpenGL for generators of shaders.
	opengl::GLInfo getGLInfo();
}
