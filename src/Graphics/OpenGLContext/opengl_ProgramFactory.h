#pragma once
#include "opengl_GLInfo.h"
#include "GLSL/glsl_Program.h"

namespace opengl {

	class CachedUseProgram;

	class ProgramFactory : public glsl::ProgramFactory
	{
	public:
		ProgramFactory(const GLInfo & _glinfo, CachedUseProgram * _useProgram);

		std::unique_ptr<glsl::VertexShader> createVertexShader(const std::string & _source) override;

		std::unique_ptr<glsl::Program> createProgram(const glsl::VertexShader & _vertexShader,
			const std::string & _fragmentSource, const glsl::ProgramParams & _params) override;

		std::unique_ptr<glsl::Program> loadProgram(std::istream & _is, const glsl::ProgramParams & _params) override;

		const char * getStorageName() const override;

		std::vector<std::string> getStorageVersions() const override;

		bool isError() const override;

	private:
		const GLInfo & m_glinfo;
		CachedUseProgram * m_useProgram;
	};

}
