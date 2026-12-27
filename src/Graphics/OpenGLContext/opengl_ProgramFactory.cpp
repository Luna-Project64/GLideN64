#include <assert.h>
#include <istream>
#include <Combiner.h>
#include <Graphics/ObjectHandle.h>
#include "GLFunctions.h"
#include "GLSL/glsl_Utils.h"
#include "opengl_CachedFunctions.h"
#include "opengl_ProgramFactory.h"
#include "opengl_Utils.h"

using namespace opengl;

namespace {

	class VertexShaderGL : public glsl::VertexShader
	{
	public:
		explicit VertexShaderGL(GLuint _shader) : shader(_shader) {}
		~VertexShaderGL() { glDeleteShader(shader); }

		const GLuint shader;
	};

	class ProgramGL : public glsl::Program
	{
	public:
		ProgramGL(GLuint _program, CachedUseProgram * _useProgram)
			: m_program(_program)
			, m_useProgram(_useProgram)
		{
		}

		~ProgramGL()
		{
			m_useProgram->useProgram(graphics::ObjectHandle::null);
			glDeleteProgram(GLuint(m_program));
		}

		void use() override
		{
			m_useProgram->useProgram(m_program);
		}

		void unuse() override
		{
			m_useProgram->useProgram(graphics::ObjectHandle::null);
		}

		int locateUniform(const char * _name) override
		{
			return glGetUniformLocation(GLuint(m_program), _name);
		}

		void setUniform(int _location, const int * _values, int _count) override
		{
			switch (_count) {
			case 1: glUniform1i(_location, _values[0]); break;
			case 2: glUniform2i(_location, _values[0], _values[1]); break;
			case 4: glUniform4i(_location, _values[0], _values[1], _values[2], _values[3]); break;
			default: assert(false);
			}
		}

		void setUniform(int _location, const float * _values, int _count) override
		{
			switch (_count) {
			case 1: glUniform1f(_location, _values[0]); break;
			case 2: glUniform2f(_location, _values[0], _values[1]); break;
			case 3: glUniform3fv(_location, 1, _values); break;
			case 4: glUniform4fv(_location, 1, _values); break;
			default: assert(false);
			}
		}

		bool getBinary(std::vector<char> & _buffer) override
		{
			GLint binaryLength = 0;
			glGetProgramiv(GLuint(m_program), GL_PROGRAM_BINARY_LENGTH, &binaryLength);
			if (binaryLength < 1)
				return false;

			std::vector<char> binary(binaryLength);
			GLenum binaryFormat;
			glGetProgramBinary(GLuint(m_program), binaryLength, &binaryLength, &binaryFormat, binary.data());
			if (Utils::isGLError())
				return false;

			const char * formatData = reinterpret_cast<const char *>(&binaryFormat);
			const char * lengthData = reinterpret_cast<const char *>(&binaryLength);
			_buffer.insert(_buffer.end(), formatData, formatData + sizeof(binaryFormat));
			_buffer.insert(_buffer.end(), lengthData, lengthData + sizeof(binaryLength));
			_buffer.insert(_buffer.end(), binary.data(), binary.data() + binaryLength);
			return true;
		}

	private:
		graphics::ObjectHandle m_program;
		CachedUseProgram * m_useProgram;
	};

	GLuint compileShader(GLenum _type, const std::string & _source)
	{
		const GLuint shader = glCreateShader(_type);
		const GLchar * strShaderData = _source.data();
		glShaderSource(shader, 1, &strShaderData, nullptr);
		glCompileShader(shader);
		if (!glsl::Utils::checkShaderCompileStatus(shader))
			glsl::Utils::logErrorShader(_type, _source);
		return shader;
	}

}

ProgramFactory::ProgramFactory(const GLInfo & _glinfo, CachedUseProgram * _useProgram)
	: m_glinfo(_glinfo)
	, m_useProgram(_useProgram)
{
}

std::unique_ptr<glsl::VertexShader> ProgramFactory::createVertexShader(const std::string & _source)
{
	return std::unique_ptr<glsl::VertexShader>(new VertexShaderGL(compileShader(GL_VERTEX_SHADER, _source)));
}

std::unique_ptr<glsl::Program> ProgramFactory::createProgram(const glsl::VertexShader & _vertexShader,
	const std::string & _fragmentSource, const glsl::ProgramParams & _params)
{
	const GLuint fragmentShader = compileShader(GL_FRAGMENT_SHADER, _fragmentSource);

	const GLuint program = glCreateProgram();
	glsl::Utils::locateAttributes(program, _params.rect, _params.textures);
	glAttachShader(program, static_cast<const VertexShaderGL &>(_vertexShader).shader);
	glAttachShader(program, fragmentShader);
	if (_params.storable && CombinerInfo::get().isShaderCacheSupported()) {
		if (IS_GL_FUNCTION_VALID(glProgramParameteri))
			glProgramParameteri(program, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
	}
	glLinkProgram(program);
	assert(glsl::Utils::checkProgramLinkStatus(program));
	glDeleteShader(fragmentShader);

	return std::unique_ptr<glsl::Program>(new ProgramGL(program, m_useProgram));
}

std::unique_ptr<glsl::Program> ProgramFactory::loadProgram(std::istream & _is, const glsl::ProgramParams & _params)
{
	GLenum binaryFormat;
	GLint  binaryLength;
	_is.read((char*)&binaryFormat, sizeof(binaryFormat));
	_is.read((char*)&binaryLength, sizeof(binaryLength));
	std::vector<char> binary(binaryLength);
	_is.read(binary.data(), binaryLength);

	const GLuint program = glCreateProgram();
	glsl::Utils::locateAttributes(program, _params.rect, _params.textures);
	glProgramBinary(program, binaryFormat, binary.data(), binaryLength);
	assert(glsl::Utils::checkProgramLinkStatus(program));

	return std::unique_ptr<glsl::Program>(new ProgramGL(program, m_useProgram));
}

const char * ProgramFactory::getStorageName() const
{
	return m_glinfo.isGLESX ? "GLES" : "OpenGL";
}

std::vector<std::string> ProgramFactory::getStorageVersions() const
{
	return {
		reinterpret_cast<const char *>(glGetString(GL_RENDERER)),
		reinterpret_cast<const char *>(glGetString(GL_VERSION))
	};
}

bool ProgramFactory::isError() const
{
	return Utils::isGLError();
}
