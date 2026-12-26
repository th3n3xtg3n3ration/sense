// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// A ready view as a card in the chat.
#pragma once
#include "gfx.h"
#include "view.h"

#define MSG_GAP 12
int view_height(const struct view *v);
void view_draw(struct app *a, struct canvas *c, const struct view *v, int x, int y, int w);
