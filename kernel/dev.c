// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// The serial port, the interrupt controller, the timer, the clock and power.
#include "kernel.h"

#define UART (pi ? 0xFE201000ull : 0x09000000ull)
#define GICD (pi ? 0xFF841000ull : 0x08000000ull)
#define GICC (pi ? 0xFF842000ull : 0x08010000ull)
#define RTC 0x09010000ull
#define TIMER_IRQ 27
#define HZ 200

static u64 freq;

void uart_init(void)
{
	w32(UART + 0x30, 0);
	w32(UART + 0x44, 0x7FF);
	w32(UART + 0x2C, (3 << 5) | (1 << 4));
	w32(UART + 0x30, 0x301);
}

void uart_putc(char c)
{
	if (c == '\n')
		uart_putc('\r');
	while (r32(UART + 0x18) & (1 << 5))
		;
	w32(UART, (u8)c);
}

int uart_getc(void) { return r32(UART + 0x18) & (1 << 4) ? -1 : (int)(r32(UART) & 0xFF); }

void gic_init(void)
{
	w32(GICD, 1);
	gic_cpu_init();
}

// Each processor has its own timer interrupt and its own way in for calls.
void gic_cpu_init(void)
{
	w32(GICD + 0x100, 1u << TIMER_IRQ | 1);
	w32(GICC + 4, 0xFF);
	w32(GICC, 1);
}

// Sends the interrupt of a device to the first processor.
void gic_enable(u32 irq)
{
	u64 r = GICD + 0x800 + irq / 4 * 4;
	w32(r, (r32(r) & ~(0xFFu << irq % 4 * 8)) | 1u << irq % 4 * 8);
	w32(GICD + 0x100 + irq / 32 * 4, 1u << irq % 32);
}

// Interrupt 0 only says "look again": the processor leaves its sleep.
void gic_send(int cpu) { w32(GICD + 0xF00, 1u << (16 + cpu)); }

static u64 ticks(void) { u64 v; asm volatile("isb; mrs %0, cntvct_el0" : "=r"(v)); return v; }

static void rearm(void) { asm volatile("msr cntv_tval_el0, %0; isb" : : "r"(freq / HZ)); }

void timer_init(void)
{
	asm volatile("mrs %0, cntfrq_el0" : "=r"(freq));
	timer_cpu_init();
}

void timer_start(void)
{
	rearm();
	asm volatile("msr cntv_ctl_el0, %0; isb" : : "r"(1ull));
}

void timer_stop(void) { asm volatile("msr cntv_ctl_el0, xzr; isb"); }

void timer_cpu_init(void)
{
	timer_start();
	asm volatile("msr cntkctl_el1, %0; isb" : : "r"(2ull));  // Programs may read the counter.
}

u64 now_us(void)
{
	u64 t = ticks();
	return t / freq * 1000000 + t % freq * 1000000 / freq;
}

// A Pi has no clock that goes on without power. It begins at the time of its last file (main.c).
u64 clock_base = 1767225600;  // The first day of 2026.
u64 now_unix(void) { return pi ? clock_base + now_us() / 1000000 : r32(RTC); }

void irq_handle(void)
{
	u32 id = r32(GICC + 0xC);
	if ((id & 0x3FF) >= 1020)
		return;
	if ((id & 0x3FF) == TIMER_IRQ) {
		rearm();
		if (!this_cpu()->id) {
			console_input();
			input_poll();
			usb_poll();
			nic_poll();
			net_tick();
			sound_tick();
			wake_timers();
		}
		if (!rule_go_on(this_cpu()))
			this_cpu()->resched = 1;
	}
	if (nic_irq && (id & 0x3FF) == nic_irq)
		nic_poll();
	w32(GICC + 0x10, id);
}

void power(int how)
{
	static int once;  // A panic in a kernel on trial asks for a restart as well.
	if (once++)
		for (;;)
			asm volatile("wfi");
	if (pi)
		pi_power(how);
	register u64 x0 asm("x0") = how == POWER_REBOOT ? 0x84000009 : 0x84000008;
	asm volatile("hvc #0" : "+r"(x0) : : "x1", "x2", "x3", "memory");
	panic("the machine did not turn off");
}
