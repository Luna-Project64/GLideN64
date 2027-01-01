#include "native_Constants.h"

namespace native {

Constants & constants()
{
	static Constants instance{};
	return instance;
}

}
