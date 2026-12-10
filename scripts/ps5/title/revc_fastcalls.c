/*
 * Calls the GL runtime makes several times per draw that go through the kernel
 * library in a title. A profile of the game showed 40% of the main thread's
 * time in clock_gettime and 9% in pthread_getspecific (thread-local variables
 * are "emulated" in this toolchain), so both are linked with --wrap to these.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <x86intrin.h>

int __real_clock_gettime(clockid_t id, struct timespec *ts);
void *__real___emutls_get_address(void *control);

/* The monotonic clock from the CPU's time stamp counter, which runs at a fixed
 * rate. The rate is measured against the real clock during the first second. */
static int64_t clock_base_ns, clock_adjust;
static uint64_t clock_base_tsc, clock_check_tsc, clock_hz;
static uint64_t clock_mult;                     /* ns per tick, 32.32 */
static int clock_state;                         /* 0 new, 1 measuring, 2 ready, 3 busy */

static int64_t real_monotonic(void)
{
	struct timespec ts;
	__real_clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000000000ll + ts.tv_nsec;
}

/* The clock and the counter at the same moment (the quickest of a few tries). */
static int64_t clock_pair(uint64_t *tsc)
{
	uint64_t best = ~0ull;
	int64_t ns = 0;
	for(int i = 0; i < 8; i++){
		uint64_t a = __rdtsc();
		int64_t t = real_monotonic();
		uint64_t b = __rdtsc();
		if(b - a < best){
			best = b - a;
			ns = t;
			*tsc = a + (b - a) / 2;
		}
	}
	return ns;
}

static int64_t clock_at(uint64_t tsc)
{
	return clock_base_ns + (int64_t)(((unsigned __int128)(tsc - clock_base_tsc) * clock_mult) >> 32)
		+ __atomic_load_n(&clock_adjust, __ATOMIC_RELAXED);
}

int __wrap_clock_gettime(clockid_t id, struct timespec *ts)
{
	if(id != CLOCK_MONOTONIC && id != CLOCK_MONOTONIC_FAST && id != CLOCK_MONOTONIC_PRECISE)
		return __real_clock_gettime(id, ts);

	int state = __atomic_load_n(&clock_state, __ATOMIC_ACQUIRE);
	if(state != 2){
		int expected = state;
		if(state == 0 && __atomic_compare_exchange_n(&clock_state, &expected, 3, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)){
			clock_base_ns = clock_pair(&clock_base_tsc);
			__atomic_store_n(&clock_state, 1, __ATOMIC_RELEASE);
		}else if(state == 1){
			int64_t now = real_monotonic();
			if(now - clock_base_ns > 1000000000ll &&
			   __atomic_compare_exchange_n(&clock_state, &expected, 3, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)){
				uint64_t tsc;
				int64_t ns = clock_pair(&tsc);
				clock_mult = ((unsigned __int128)(ns - clock_base_ns) << 32) / (tsc - clock_base_tsc);
				clock_hz = (unsigned __int128)(tsc - clock_base_tsc) * 1000000000ull / (ns - clock_base_ns);
				clock_base_ns = ns;
				clock_base_tsc = clock_check_tsc = tsc;
				__atomic_store_n(&clock_state, 2, __ATOMIC_RELEASE);
				printf("clock: time stamp counter runs at %llu Hz\n", (unsigned long long)clock_hz);
			}
		}
		return __real_clock_gettime(id, ts);
	}

	uint64_t tsc = __rdtsc();
	int64_t ns = clock_at(tsc);
	/* Every 5 s, catch up if the real clock got ahead (the console slept). */
	uint64_t checked = __atomic_load_n(&clock_check_tsc, __ATOMIC_RELAXED);
	if(tsc > checked && tsc - checked > clock_hz * 5 &&
	   __atomic_compare_exchange_n(&clock_check_tsc, &checked, tsc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)){
		int64_t behind = real_monotonic() - ns;
		if(behind > 2000000){
			__atomic_fetch_add(&clock_adjust, behind, __ATOMIC_RELAXED);
			ns += behind;
		}
	}
	ts->tv_sec = ns / 1000000000ll;
	ts->tv_nsec = ns % 1000000000ll;
	return 0;
}

/* Thread-local addresses never change while their thread lives, and the main
 * thread (the only one that draws) lives as long as the game: remember its.
 * The thread is told apart by the CPU's thread pointer. */
static uintptr_t emutls_main;
static struct { void *control, *address; } emutls_cache[256];

static inline uintptr_t thread_pointer(void)
{
	uintptr_t p;
	__asm__("movq %%fs:0, %0" : "=r"(p));
	return p;
}

static void *other_thread(void *arg)
{
	(void)arg;
	return (void *)thread_pointer();
}

/* From the main thread. Stays off unless another thread really has another
 * thread pointer. */
void revc_fast_tls_init(void)
{
	uintptr_t mine = thread_pointer();
	pthread_t t;
	void *other = NULL;
	if(mine && pthread_create(&t, NULL, other_thread, NULL) == 0 && pthread_join(t, &other) == 0 &&
	   other && (uintptr_t)other != mine)
		emutls_main = mine;
	printf("thread-local cache: %s (%p, other thread %p)\n", emutls_main ? "on" : "off", (void *)mine, other);
}

void *__wrap___emutls_get_address(void *control)
{
	if(emutls_main == 0 || thread_pointer() != emutls_main)
		return __real___emutls_get_address(control);
	unsigned i = ((uintptr_t)control >> 4) & 255;
	if(emutls_cache[i].control != control){
		emutls_cache[i].address = __real___emutls_get_address(control);
		emutls_cache[i].control = control;
	}
	return emutls_cache[i].address;
}
