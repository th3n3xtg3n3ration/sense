// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The repair of what the model often forgets in an app (user/mend.c).
#include "../user/mend.c"

int printf(const char *, ...), vsnprintf(char *, unsigned long, const char *, __builtin_va_list);
void abort(void);
#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); abort(); } } while (0)

int fmt(char *o, u64 n, const char *f, ...)
{
	__builtin_va_list a;
	__builtin_va_start(a, f);
	int k = vsnprintf(o, n, f, a);
	__builtin_va_end(a);
	return k;
}

int main(void)
{
	char c[400];
	#define APP "app(\"Breathing\", 360, 400)\nfunction draw() {\n  title(\"Breathe\")\n  %sbuttons([\"Slower\", \"Faster\"], 330)\n  if (pressed === \"Slower\") slower()\n}\n"
	char right[400];
	fmt(c, sizeof c, APP, ""), fmt(right, sizeof right, APP, "const pressed = ");
	CHECK(mend(c, sizeof c, "pressed is not defined (line 5)") && !strcmp(c, right));
	CHECK(!mend(c, sizeof c, "pressed is not defined (line 5)"));  // There is nothing left to repair.
	fmt(c, sizeof c, APP, "");
	CHECK(!mend(c, sizeof c, "pressed is not defined (line 4)"));  // The row stands below.
	CHECK(!mend(c, sizeof c, "nope is not a function (line 5)"));
	CHECK(!mend(c, sizeof c, " is not defined (line 5)") && !mend(c, sizeof c, "") && !mend(c, sizeof c, "9x is not defined (line 5)"));
	CHECK(!mend(c, strlen(c) + 8, "pressed is not defined (line 5)"));  // No room.
	CHECK(mend(c, sizeof c, "pressed is not defined (line 99999999999)") && !strcmp(c, right));
	// Two rows: the last one above the error is meant.
	strlcpy(c, "buttons([\"A\"], 90)\nbuttons([\"B\"], 150)\nif (b) save(1)", sizeof c);
	CHECK(mend(c, sizeof c, "b is not defined (line 3)") && !strcmp(c, "buttons([\"A\"], 90)\nconst b = buttons([\"B\"], 150)\nif (b) save(1)"));
	printf("mend: ok\n");
	return 0;
}
