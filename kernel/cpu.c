// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The processors. Programs run on all of them at the same time. The kernel does
// not: one lock is held from the moment a processor enters the kernel until it
// leaves, so the rest of the kernel can be written as if there were only one.
#include "kernel.h"

#define STACK 16384

struct cpu cpus[NCPU];
int ncpus = 1;
__attribute__((aligned(16))) u8 cpu_stacks[NCPU][STACK];

// Whichever processor sees the open lock first takes it. Serving them in the
// order in which they came is fairer, but in a virtual machine the next one in
// the row may not be running at all, and then everybody waits for it. A waiting
// processor sleeps until the lock is written to.
static u32 locked;

void kernel_enter(void)
{
	u32 a, one = 1;
	asm volatile("sevl\n1: wfe\n2: ldaxr %w0, [%1]\n cbnz %w0, 1b\n stxr %w0, %w2, [%1]\n cbnz %w0, 2b"
		     : "=&r"(a) : "r"(&locked), "r"(one) : "memory");
	// Another kernel is about to take this one's place, and only one processor sees to it.
	if (next_leaving && this_cpu()->id != next_leaving - 1)
		next_leave();
}

int kernel_stay;  // The next way out of trap() leads back into the kernel, so the lock stays as it is.
void kernel_leave(void)
{
	if (kernel_stay)
		kernel_stay = 0;
	else
		__atomic_store_n(&locked, 0, __ATOMIC_RELEASE);
}

// Something can run now. Wakes a processor that has nothing to do.
void cpu_kick(void)
{
	struct cpu *me = this_cpu();
	if (me->run == &me->idle && !me->claimed) {  // This one looks for work next.
		me->claimed = 1;
		return;
	}
	for (int i = 0; i < ncpus; i++)
		if (cpus[i].idling) {
			cpus[i].idling = 0;
			barrier();
			gic_send(i);
			return;
		}
}

// What a processor does when no process is ready. The first one keeps its timer,
// because it reads the keyboard and wakes the sleepers. The others stop theirs,
// and sleep until they are called.
void idle_loop(void)
{
	for (;;) {
		schedule();
		struct cpu *c = this_cpu();  // It never changes here: nobody else runs this loop.
		c->idling = 1;
		if (c->id)
			timer_stop();
		kernel_leave();
		asm volatile("dsb sy; wfi");
		kernel_enter();
		c->idling = 0;
		irq_handle();
	}
}

static void cpu_init(int i)
{
	struct cpu *c = &cpus[i];
	asm volatile("msr tpidr_el1, %0" : : "r"(c));
	c->id = i;
	c->idle.state = PROC_RUNNING;
	c->idle.l1 = kernel_table;
	c->slice_start = now_us();
	strlcpy(c->idle.name, "idle", sizeof c->idle.name);
}

// The first processor. Its idle loop starts when it first has nothing to do.
void cpu_first(void)
{
	cpu_init(0);
	cpus[0].idle.ctx.x19_30[11] = (u64)idle_loop;
	cpus[0].idle.ctx.sp = (u64)cpu_stacks[1];
	kernel_enter();
}

// The others come here from boot.S, each on its own stack.
void secondary_main(int i)
{
	kernel_enter();
	use_table(kernel_table);
	gic_cpu_init();
	timer_cpu_init();
	cpu_init(i);
	cpus[i].run = &cpus[i].idle;
	cpus[i].online = 1;
	idle_loop();
}

// Asks the firmware for one processor.
int cpu_start(int i)
{
	if (i >= NCPU)
		return 0;
	u64 until = now_us() + 2000000, at;
	asm volatile("ldr %0, =secondary_start" : "=r"(at));
	if (next_on_trial() || pi) {
		if (pi ? !pi_cpu(i, at) : !next_cpu(i, at))
			return 0;
	} else {
		register u64 x0 asm("x0") = 0xC4000003, x1 asm("x1") = (u64)i, x2 asm("x2") = at, x3 asm("x3") = (u64)i;
		asm volatile("hvc #0" : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3) : : "memory");
		if (x0)
			return 0;
	}
	kernel_leave();
	while (!__atomic_load_n(&cpus[i].online, __ATOMIC_ACQUIRE) && now_us() < until)
		asm volatile("yield");
	kernel_enter();
	if (!cpus[i].online) {
		kprintf("processor %d did not start\n", i);
		return 0;
	}
	ncpus = i + 1;
	return 1;
}

void cpu_start_others(void)
{
	for (int i = 1; cpu_start(i); i++)
		;
	kprintf("processors: %d\n", ncpus);
}

// The time that a processor had nothing to do, as an average of all.
u64 idle_time(void)
{
	u64 sum = 0, t = now_us();
	for (int i = 0; i < ncpus; i++) {
		struct cpu *c = &cpus[i];
		sum += c->idle.cpu_us;
		if (c->run == &c->idle && t > c->slice_start)
			sum += t - c->slice_start;
	}
	return sum / (u64)ncpus;
}
