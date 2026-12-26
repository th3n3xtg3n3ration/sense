// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Repairs of slips that the model makes again and again, done by code and not by asking it once more.
#pragma once
#include "sense.h"

// The error is as the engine says it, "pressed is not defined (line 26)". Gives 1 when the program was changed.
int mend(char *code, u64 room, const char *error);
