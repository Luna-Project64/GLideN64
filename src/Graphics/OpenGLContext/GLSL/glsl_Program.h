#pragma once
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

namespace glsl {

	// Compiled and linked program. Hides the graphics API from the shaders code.
	class Program
	{
	public:
		virtual ~Program() {}

		virtual void use() = 0;

		// Leaves no program active.
		virtual void unuse() = 0;

		// Returns -1 when the program has no such uniform.
		virtual int locateUniform(const char * _name) = 0;

		// Program must be active. _count is the number of vector components.
		virtual void setUniform(int _location, const int * _values, int _count) = 0;
		virtual void setUniform(int _location, const float * _values, int _count) = 0;

		void setUniform(int _location, int _value) { setUniform(_location, &_value, 1); }
		void setUniform(int _location, float _value) { setUniform(_location, &_value, 1); }

		// Appends the binary form to the buffer. ProgramFactory::loadProgram() reads it back.
		virtual bool getBinary(std::vector<char> & _buffer) = 0;
	};

	class VertexShader
	{
	public:
		virtual ~VertexShader() {}
	};

	struct ProgramParams
	{
		bool rect;
		bool textures;
		// Program will be saved to the shaders storage.
		bool storable;
	};

	// Creates programs from the text of shaders.
	class ProgramFactory
	{
	public:
		virtual ~ProgramFactory() {}

		virtual std::unique_ptr<VertexShader> createVertexShader(const std::string & _source) = 0;

		virtual std::unique_ptr<Program> createProgram(const VertexShader & _vertexShader,
			const std::string & _fragmentSource, const ProgramParams & _params) = 0;

		// Returns nullptr when the program can't be loaded.
		virtual std::unique_ptr<Program> loadProgram(std::istream & _is, const ProgramParams & _params) = 0;

		// Part of the storage file name.
		virtual const char * getStorageName() const = 0;

		// Stored binaries are valid only while all these strings are the same.
		virtual std::vector<std::string> getStorageVersions() const = 0;

		virtual bool isError() const = 0;
	};

}
