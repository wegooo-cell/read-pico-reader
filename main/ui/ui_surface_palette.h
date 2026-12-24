/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

// S31 浅灰底下移一个 4bpp 灰阶。/ Lower pale S31 surfaces by one native 4bpp gray step.
#if KIIKO_S31_SINGLE_READER
#define UI_SURFACE_SHADE(gray) (((gray) >= 0xb0 && (gray) < 0xf0) ? (gray) - 0x10 : (gray))
#else
#define UI_SURFACE_SHADE(gray) (gray)
#endif
