// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#pragma once
#include "../include/abi.h"
#define PART_STEPS 500
#define PART_STACK 24
int part_run(const struct sz_part *p, u32 at, const i64 *in, const char *who, i64 *keep, i64 *out);  // Zero, or one of PF_*.
