#pragma once
#include <string>
#include <vector>
#include <Types.h>

namespace vulkan {

	typedef std::vector<u32> Spirv;

	enum class ShaderStage { Vertex, Fragment };

	// Descriptor sets and bindings, which are common for all programs.
	namespace bindings {
		const u32 textureSet = 0;
		const u32 firstImage = 8;	// image unit N has binding firstImage + N
		const u32 uniformSet = 1;	// binding is the shader stage
	}

	// Compiles GLSL of the OpenGL backend. Returns empty code on error.
	Spirv compileShader(ShaderStage _stage, const std::string & _source);

	std::string getShaderCompilerVersion();
}
