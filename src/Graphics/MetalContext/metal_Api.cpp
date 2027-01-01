#define NS_PRIVATE_IMPLEMENTATION
#define CA_PRIVATE_IMPLEMENTATION
#define MTL_PRIVATE_IMPLEMENTATION
#include "metal_Api.h"
#include <objc/message.h>

namespace metal {

const char * errorText(const NS::Error * _error)
{
	if (_error == nullptr || _error->localizedDescription() == nullptr)
		return "unknown error";
	return _error->localizedDescription()->utf8String();
}

template<class T>
static void setProperty(CA::MetalLayer * _layer, const char * _setter, T _value)
{
	reinterpret_cast<void (*)(void *, SEL, T)>(objc_msgSend)(_layer, sel_registerName(_setter), _value);
}

void setDisplaySync(CA::MetalLayer * _layer, bool _enable)
{
	setProperty<bool>(_layer, "setDisplaySyncEnabled:", _enable);
}

void setMaximumDrawableCount(CA::MetalLayer * _layer, unsigned _count)
{
	setProperty<unsigned long>(_layer, "setMaximumDrawableCount:", _count);
}

void setOpaque(CA::MetalLayer * _layer)
{
	setProperty<bool>(_layer, "setOpaque:", true);
}

}
