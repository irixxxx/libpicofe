/*
 * 3DS (libctru) implementation of the OS-level plat_* functions
 *
 * This work is licensed under the terms of any of these licenses
 * (at your option):
 *  - GNU GPL, version 2 or later.
 *  - GNU LGPL, version 2.1 or later.
 *  - MAME license.
 * See the COPYING file in the top-level directory.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <malloc.h>
#include <dirent.h>
#include <3ds/types.h>
#include <3ds/os.h>
#include <3ds/svc.h>
#include <3ds/services/apt.h>
#include <3ds/services/mcuhwc.h>
#include <3ds/result.h>

#include "../plat.h"
#include "../lprintf.h"

static int mcu_initialized;

int plat_is_dir(const char *path)
{
	DIR *dir;
	if ((dir = opendir(path))) {
		closedir(dir);
		return 1;
	}
	return 0;
}

void plat_sleep_ms(int ms)
{
	svcSleepThread((s64)ms * 1000000);
}

int plat_wait_event(int *fds_hnds, int count, int timeout_ms)
{
	// only async (polled) input devices here
	if (timeout_ms > 0)
		plat_sleep_ms(timeout_ms);
	return -1;
}

unsigned int plat_get_ticks_ms(void)
{
	return svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000);
}

unsigned int plat_get_ticks_us(void)
{
	return svcGetSystemTick() * 1000000ull / SYSCLOCK_ARM11;
}

void plat_wait_till_us(unsigned int us_to)
{
	int diff = us_to - plat_get_ticks_us();
	if (diff > 0)
		svcSleepThread((s64)diff * 1000);
}

void *plat_mmap(unsigned long addr, size_t size, int need_exec, int is_fixed)
{
	void *ret;
	if (is_fixed)
		return NULL;
	ret = memalign(4096, size);
	if (ret)
		memset(ret, 0, size);
	return ret;
}

void *plat_mremap(void *ptr, size_t oldsize, size_t newsize)
{
	void *ret = plat_mmap(0, newsize, 0, 0);
	if (ret == NULL)
		return NULL;
	memcpy(ret, ptr, oldsize < newsize ? oldsize : newsize);
	free(ptr);
	return ret;
}

void plat_munmap(void *ptr, size_t size)
{
	free(ptr);
}

// needs svcControlProcessMemory access (Luma3DS gives it to 3dsx homebrew)
int plat_mem_set_exec(void *ptr, size_t size)
{
	u32 start = (u32)ptr & ~0xfff;
	u32 end = ((u32)ptr + size + 0xfff) & ~0xfff;
	Handle proc = 0;
	Result r;

	r = svcDuplicateHandle(&proc, CUR_PROCESS_HANDLE);
	if (R_FAILED(r))
		return -1;
	r = svcControlProcessMemory(proc, start, 0, end - start, MEMOP_PROT,
		MEMPERM_READ | MEMPERM_WRITE | MEMPERM_EXECUTE);
	svcCloseHandle(proc);
	if (R_FAILED(r)) {
		lprintf("svcControlProcessMemory %08x %x: %08x\n",
			(unsigned int)start, (unsigned int)(end - start), (unsigned int)r);
		return -1;
	}
	return 0;
}

void plat_debug_cat(char *str)
{
}

void lprintf(const char *fmt, ...)
{
	va_list vl;

	va_start(vl, fmt);
	vprintf(fmt, vl);
	va_end(vl);
}

// instead of cpu clock this adjusts syscore cputime limit
#ifdef SYSCORE_AS_CPU_CLOCK
static int cpu_clock_get(void)
{
	u32 percent = 0;
	Result r;

	r = APT_GetAppCpuTimeLimit(&percent);
	if (R_FAILED(r))
		lprintf("APT_GetAppCpuTimeLimit failed: %x\n", r);
	return percent;
}

static int cpu_clock_set(int cpu_clock)
{
	Result r = APT_SetAppCpuTimeLimit(cpu_clock);
	if (R_FAILED(r)) {
		lprintf("APT_SetAppCpuTimeLimit failed: %x\n", r);
		return -1;
	}
	return 0;
}
#else
#define cpu_clock_get NULL
#define cpu_clock_set NULL
#endif

static int bat_capacity_get(void)
{
	int result = -1;
	u8 pct = 0;
	Result r;

	if (mcu_initialized) {
		r = MCUHWC_GetBatteryLevel(&pct);
		if (R_SUCCEEDED(r))
			result = pct;
		//lprintf("MCUHWC_GetBatteryLevel: %x %d\n", r, pct);
	}
	return result;
}

struct plat_target plat_target = {
	cpu_clock_get,
	cpu_clock_set,
	bat_capacity_get,
};

int plat_target_init(void)
{
	Result r = mcuHwcInit();
	mcu_initialized = R_SUCCEEDED(r);
	if (!mcu_initialized)
		lprintf("mcuHwcInit failed: %x\n", r);
#ifdef SYSCORE_AS_CPU_CLOCK
	cpu_clock_set(35);
#endif
	return 0;
}

void plat_target_setup_input(void)
{
}

void plat_target_finish(void)
{
	if (mcu_initialized)
		mcuHwcExit();
}
