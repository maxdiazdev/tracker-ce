// Included before every file of the desktop build: the standard headers that the ARM toolchain
// pulls in on its own, and stand-ins for the parts of the ARM compiler the code relies on.
#ifndef DESKTOP_PREFIX_H_
#define DESKTOP_PREFIX_H_

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
#include <algorithm>
#include <array>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#endif

#undef DISABLE_GLOBAL_INTERRUPTS
#undef ENABLE_GLOBAL_INTERRUPTS

#endif /* DESKTOP_PREFIX_H_ */
