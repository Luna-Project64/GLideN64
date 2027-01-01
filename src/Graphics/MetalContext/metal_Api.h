#pragma once

/*
The only place, which includes metal-cpp.
Both Objective-C and windows.h define BOOL, so the one of Objective-C gets another name here.
*/
#define BOOL OBJC_BOOL_
#include <Foundation/Foundation.hpp>
#include <Metal/Metal.hpp>
#include <QuartzCore/QuartzCore.hpp>
#undef BOOL

namespace metal {

	template<class T>
	using Ptr = NS::SharedPtr<T>;

	// Takes ownership of an object, which is returned by alloc(), new...() or copy().
	template<class T>
	Ptr<T> own(T * _object) { return NS::TransferPtr(_object); }

	// Keeps an object, which is owned by others or by the autorelease pool.
	template<class T>
	Ptr<T> keep(T * _object) { return NS::RetainPtr(_object); }

	// Frees temporary objects, which are made by Metal in this scope.
	class AutoreleaseScope
	{
	public:
		AutoreleaseScope() : m_pool(NS::AutoreleasePool::alloc()->init()) {}
		~AutoreleaseScope() { m_pool->release(); }
		AutoreleaseScope(const AutoreleaseScope &) = delete;
		AutoreleaseScope & operator=(const AutoreleaseScope &) = delete;

	private:
		NS::AutoreleasePool * m_pool;
	};

	// The result is valid until the end of the current AutoreleaseScope.
	inline NS::String * string(const char * _text) { return NS::String::string(_text, NS::UTF8StringEncoding); }

	const char * errorText(const NS::Error * _error);

	// Properties of CAMetalLayer, which metal-cpp does not have.
	void setDisplaySync(CA::MetalLayer * _layer, bool _enable);
	void setMaximumDrawableCount(CA::MetalLayer * _layer, unsigned _count);
	void setOpaque(CA::MetalLayer * _layer);
}
