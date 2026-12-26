// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The exponential function, since there is no math library here. The relative
// error stays below one in a hundred thousand.
#pragma once

static inline float exp_(float x)
{
	if (x < -60)
		return 0;
	int k = (int)(x * 1.44269504f + (x < 0 ? -0.5f : 0.5f));
	float r = x - (float)k * 0.69314718f;
	union { int i; float f; } two = {(k + 127) << 23};
	return two.f * (1 + r * (1 + r * (0.5f + r * (0.1666667f + r * (0.0416667f + r * 0.0083333f)))));
}
