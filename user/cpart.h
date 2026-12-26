// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

#pragma once
#include "../include/abi.h"
// Turns a small C into a part of the kernel. Returns what is wrong, a text for L(), or
// NULL. The line is the one where it went wrong.
const char *part_build(const char *src, struct sz_part *out, int *line);
