// PS5 (ps5-payload-sdk) diagnostics: a log file, a start-up check of the
// files reVC needs, and a crash report with addresses for addr2line.
#ifdef __PROSPERO__

#include <errno.h>
#include <signal.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#include <ps5/klog.h>

int main(int argc, char *argv[]);

static char ps5LogPath[512];

char *casepath(char const *path, bool checkPathFirst);

static bool
Exists(const char *path)
{
	struct stat st;
	if(stat(path, &st) == 0)
		return true;
	// PC copies mix letter case (Text/, DATA/...); the game resolves that with casepath()
	char *real = casepath(path, false);
	bool ok = real && stat(real, &st) == 0;
	free(real);
	return ok;
}

// write(2) only: safe inside a signal handler
static void
RawLog(const char *s)
{
	// the log file itself: stderr may not have been redirected to it
	write(fileno(stdout), s, strlen(s));
#ifndef REVC_PS5_TITLE
	klog_puts(s);
#endif
}

static void
RawLogf(const char *fmt, ...)
{
	char buf[256];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	RawLog(buf);
}

// Is v inside this program's code, going by main's address? (a title is loaded
// at 4 MiB, so "main - 48 MiB" would wrap around)
static bool
IsCodeAddress(uintptr_t v, uintptr_t base)
{
	uintptr_t low = base > (48 << 20) ? base - (48 << 20) : 0x400000;
	return v > low && v < base + (48 << 20);
}

static void
CrashHandler(int sig, siginfo_t *si, void *ucv)
{
	ucontext_t *uc = (ucontext_t *)ucv;
	uintptr_t base = (uintptr_t)&main;

	// the fault itself first, in case reading the context faults too
	RawLogf("\n*** reVC crashed: signal %d, fault address %p, main %p\n", sig, si ? si->si_addr : NULL, (void *)base);
	if(uc == NULL) {
		RawLog("*** no context\n");
		signal(sig, SIG_DFL);
		raise(sig);
		return;
	}
#ifdef REVC_PS5_TITLE
	// The SDK's ucontext_t doesn't match what a title gets: print it raw, then
	// the code addresses above this frame (the crashed thread's own stack).
	{
		const uintptr_t *w = (const uintptr_t *)ucv;
		for(int i = 0; i < 48; i += 4)
			RawLogf("*** uc+%03x: %llx %llx %llx %llx\n", i * 8, (unsigned long long)w[i], (unsigned long long)w[i + 1],
				(unsigned long long)w[i + 2], (unsigned long long)w[i + 3]);
	}
#endif
#ifdef REVC_PS5_TITLE
	// mcontext starts at +0x40 here: rip at +0xe0, rsp at +0xf8
	uintptr_t rip = ((uintptr_t *)ucv)[0xe0 / 8];
	uintptr_t *rsp = (uintptr_t *)((uintptr_t *)ucv)[0xf8 / 8];
#else
	uintptr_t rip = uc->uc_mcontext.mc_rip;
	uintptr_t *rsp = (uintptr_t *)uc->uc_mcontext.mc_rsp;
#endif
	RawLogf("*** rip %p, main %p, rip-main %+lld\n", (void *)rip, (void *)base, (long long)(rip - base));
	RawLog("*** possible return addresses on the stack (offset from main):\n");
	int found = 0;
	for(int i = 0; i < 512 && found < 24; i++) {
		uintptr_t v = rsp[i];
		// reVC.elf is about 11 MB: keep values near main's code
		if(IsCodeAddress(v, base)) {
			RawLogf("***   %p  main%+lld\n", (void *)v, (long long)(v - base));
			found++;
		}
	}
	RawLog("*** send revc.log to the developer; map offsets with: utils/ps5/addr2line.sh <offset>\n");

#ifdef REVC_PS5_TITLE
	// The log server thread can only hand out this report while the process
	// lives: hold the crashed thread for two minutes before dying.
	RawLog("*** holding for 120 s so the log can be fetched (TCP 9030)\n");
	for(int i = 0; i < 120; i++)
		sleep(1);
#endif
	signal(sig, SIG_DFL);
	raise(sig);
}

static void
Check(const char *path, const char *what)
{
	if(Exists(path))
		printf("  ok       %s\n", path);
	else
		printf("  MISSING  %s  (%s)\n", path, what);
}

extern "C" {
size_t sceKernelGetDirectMemorySize(void);
int32_t sceKernelAvailableDirectMemorySize(off_t start, off_t end, size_t align, off_t *startOut, size_t *sizeOut);
int32_t sceKernelAllocateDirectMemory(off_t start, off_t end, size_t len, size_t align, int type, off_t *physOut);
int32_t sceKernelMapDirectMemory(void **addr, size_t len, int prot, int flags, off_t phys, size_t align);
int32_t sceKernelReleaseDirectMemory(off_t start, size_t len);
int32_t sceKernelMunmap(void *addr, size_t len);
}

// Mesa's RADV on the PS5 needs GPU-visible direct memory (type 12), and its
// first buffer (the 16 MiB command ring) has to land where the kernel puts an
// unhinted mapping, inside the 4 GiB window at 0x200000000. Log what this
// process gets, so a vkCreateDevice VK_ERROR_OUT_OF_DEVICE_MEMORY can be told
// apart: no pool, no free memory, or a mapping outside the window.
static void
ProbeGpuMemory(void)
{
	size_t pool = sceKernelGetDirectMemorySize();
	off_t freeStart = -1;
	size_t freeSize = 0;
	int32_t r = sceKernelAvailableDirectMemorySize(0, pool, 0x4000, &freeStart, &freeSize);
	printf("GPU memory: direct pool %zu MiB, largest free %zu MiB at 0x%llx (ret 0x%08x)\n",
	       pool >> 20, freeSize >> 20, (long long)freeStart, (unsigned)r);

	const size_t ring = 16 << 20, align = 2 << 20;
	off_t phys = -1;
	r = sceKernelAllocateDirectMemory(0, pool, ring, align, 12, &phys);
	if(r != 0) {
		printf("GPU memory: allocating 16 MiB of type 12 failed: 0x%08x\n", (unsigned)r);
		return;
	}
	void *va = NULL;
	r = sceKernelMapDirectMemory(&va, ring, 0x33, 0, phys, align);
	uintptr_t a = (uintptr_t)va;
	bool inWindow = a >= 0x200000000ull && a + ring <= 0x300000000ull;
	printf("GPU memory: 16 MiB mapped at %p (ret 0x%08x), %s the RADV window 0x200000000-0x2ffffffff\n",
	       va, (unsigned)r, r == 0 && inWindow ? "inside" : "OUTSIDE");
	if(r == 0)
		sceKernelMunmap(va, ring);
	sceKernelReleaseDirectMemory(phys, ring);

	// How much type-12 memory can this process actually get? (64 MiB steps, up to 4 GiB)
	static off_t chunks[64];
	int n = 0;
	for(; n < 64; n++)
		if(sceKernelAllocateDirectMemory(0, pool, 64 << 20, 2 << 20, 12, &chunks[n]) != 0)
			break;
	printf("GPU memory: allocated %d MiB in 64 MiB chunks before failing (first at 0x%llx)\n",
	       n * 64, n ? (long long)chunks[0] : -1LL);
	for(int i = 0; i < n; i++)
		sceKernelReleaseDirectMemory(chunks[i], 64 << 20);

	// The same with an explicit search range, in case end=0 means something else
	off_t s2 = -1;
	size_t z2 = 0;
	r = sceKernelAvailableDirectMemorySize(0, 0x400000000ll, 0x4000, &s2, &z2);
	printf("GPU memory: available in [0, 16 GiB): %zu MiB at 0x%llx (ret 0x%08x)\n", z2 >> 20, (long long)s2, (unsigned)r);
}

#ifdef REVC_PS5_TITLE
#include <netinet/in.h>
#include <pthread.h>
#include <sys/socket.h>

// A title's /download0 is a disk image FTP can't read, so the title serves its
// logs over TCP: `deploy.ps1 <ip> titlelog` (or any raw TCP client on port
// REVC_PS5_LOG_PORT) gets the previous run's log (usually the crash) and then
// the current one.
#define REVC_PS5_LOG_PORT 9030

// Start-up milestones, kept in memory and streamed live: they reach the PC
// even when the process dies too fast for the log file to be read.
static const char *volatile ps5Stages[64];
static volatile int ps5StageCount;
static int ps5OpenLogErrno = -1;

void
PS5_Stage(const char *what)
{
	int n = ps5StageCount;
	if(n < 64){
		ps5Stages[n] = what;
		ps5StageCount = n + 1;
	}
	printf("[stage] %s\n", what);
}

static void
SendFile(int fd, const char *path)
{
	char buf[4096];
	snprintf(buf, sizeof(buf), "===== %s =====\n", path);
	send(fd, buf, strlen(buf), 0);
	FILE *f = fopen(path, "rb");
	if(f == NULL){
		snprintf(buf, sizeof(buf), "(cannot open: %s)\n", strerror(errno));
		send(fd, buf, strlen(buf), 0);
		return;
	}
	size_t n;
	while((n = fread(buf, 1, sizeof(buf), f)) > 0)
		if(send(fd, buf, n, 0) < 0)
			break;
	fclose(f);
}

static void *
LogServer(void *)
{
	int s = socket(AF_INET, SOCK_STREAM, 0);
	if(s < 0){
		printf("log server: socket failed: %s\n", strerror(errno));
		return NULL;
	}
	int one = 1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(REVC_PS5_LOG_PORT);
	addr.sin_addr.s_addr = htonl(INADDR_ANY);
	if(bind(s, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(s, 4) != 0){
		printf("log server: port %d unavailable: %s\n", REVC_PS5_LOG_PORT, strerror(errno));
		close(s);
		return NULL;
	}
	printf("log server listening on TCP port %d\n", REVC_PS5_LOG_PORT);
	char old[520];
	snprintf(old, sizeof(old), "%s.old", ps5LogPath);
	for(;;){
		int c = accept(s, NULL, NULL);
		if(c < 0)
			continue;
		char line[256];
		snprintf(line, sizeof(line), "log file %s: %s\n", ps5LogPath,
		         ps5OpenLogErrno == 0 ? "open" : strerror(ps5OpenLogErrno));
		send(c, line, strlen(line), 0);
		SendFile(c, old);
		snprintf(line, sizeof(line), "===== live (stages, then %s) =====\n", ps5LogPath);
		send(c, line, strlen(line), 0);
		// Stream until the PC hangs up: stages as they happen, then the file's tail.
		int sentStages = 0;
		long sentBytes = 0;
		bool alive = true;
		while(alive){
			while(sentStages < ps5StageCount && alive){
				snprintf(line, sizeof(line), "stage %d: %s\n", sentStages, ps5Stages[sentStages]);
				alive = send(c, line, strlen(line), 0) >= 0;
				sentStages++;
			}
			FILE *f = fopen(ps5LogPath, "rb");
			if(f){
				char buf[2048];
				size_t n;
				fseek(f, sentBytes, SEEK_SET);
				while(alive && (n = fread(buf, 1, sizeof(buf), f)) > 0){
					alive = send(c, buf, n, 0) >= 0;
					sentBytes += n;
				}
				fclose(f);
			}
			usleep(20000);
		}
		close(c);
	}
	return NULL;
}

// Remote testing only (started when revc_autostart.txt is in the title
// folder): each connection to TCP 9031 gets the next frame as a PPM picture.
volatile int ps5ShotState; // 0 idle, 1 wanted, 2 taken
unsigned char ps5ShotPixels[3840 * 2160 * 4];
int ps5ShotWidth, ps5ShotHeight;

static void *
ShotServer(void *)
{
	int s = socket(AF_INET, SOCK_STREAM, 0);
	if(s < 0)
		return NULL;
	int one = 1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(REVC_PS5_LOG_PORT + 1);
	addr.sin_addr.s_addr = htonl(INADDR_ANY);
	if(bind(s, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(s, 4) != 0){
		printf("shot server: %s\n", strerror(errno));
		close(s);
		return NULL;
	}
	printf("shot server on TCP port %d\n", REVC_PS5_LOG_PORT + 1);
	for(;;){
		int c = accept(s, NULL, NULL);
		if(c < 0)
			continue;
		ps5ShotState = 1;
		for(int i = 0; i < 500 && ps5ShotState != 2; i++)
			usleep(10000);
		if(ps5ShotState == 2){
			// full size; GL rows come bottom first
			static unsigned char rgb[3840 * 2160 * 3];
			unsigned char *o = rgb;
			for(int y = ps5ShotHeight - 1; y >= 0; y--)
				for(int x = 0; x < ps5ShotWidth; x++, o += 3)
					memcpy(o, &ps5ShotPixels[(y * ps5ShotWidth + x) * 4], 3);
			char head[40];
			snprintf(head, sizeof(head), "P6\n%d %d\n255\n", ps5ShotWidth, ps5ShotHeight);
			send(c, head, strlen(head), 0);
			size_t total = o - rgb;
			for(size_t sent = 0; sent < total; ){
				ssize_t n = send(c, rgb + sent, total - sent, 0);
				if(n <= 0)
					break;
				sent += n;
			}
		}
		ps5ShotState = 0;
		close(c);
	}
	return NULL;
}

// Video for remote testing: while a PC is connected to TCP 9033 it gets about
// 30 frames a second, each a RecHead and 1280x720 YUV 4:2:0.
#define REC_W 1280
#define REC_H 720
#define REC_SLOTS 8
struct RecHead { double ms; int shown, stop; };
volatile int ps5RecOn;
extern volatile int ps5Shown;
extern volatile int ps5TourStop;
static unsigned char *recPixels[REC_SLOTS];
static RecHead recHeads[REC_SLOTS];
static volatile int recIn, recOut;

double
PS5_RecNow(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000.0 + ts.tv_nsec / 1000000.0;
}

// Where the next frame goes; NULL if the network can't keep up.
unsigned char *
PS5_RecSlot(void)
{
	return recIn - __atomic_load_n(&recOut, __ATOMIC_ACQUIRE) < REC_SLOTS ? recPixels[recIn % REC_SLOTS] : NULL;
}

void
PS5_RecQueue(double ms)
{
	RecHead h = { ms, ps5Shown, ps5TourStop };
	recHeads[recIn % REC_SLOTS] = h;
	__atomic_store_n(&recIn, recIn + 1, __ATOMIC_RELEASE);
}

static bool
SendAll(int c, const void *data, size_t size)
{
	const char *p = (const char *)data;
	while(size > 0){
		ssize_t n = send(c, p, size, 0);
		if(n <= 0)
			return false;
		p += n;
		size -= n;
	}
	return true;
}

static void *
VideoServer(void *)
{
	int s = socket(AF_INET, SOCK_STREAM, 0);
	int one = 1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(REVC_PS5_LOG_PORT + 3);
	addr.sin_addr.s_addr = htonl(INADDR_ANY);
	if(s < 0 || bind(s, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(s, 1) != 0){
		printf("video server: %s\n", strerror(errno));
		return NULL;
	}
	static unsigned char yuv[REC_W * REC_H * 3 / 2];
	for(;;){
		int c = accept(s, NULL, NULL);
		if(c < 0)
			continue;
		for(int i = 0; i < REC_SLOTS; i++)
			if(recPixels[i] == NULL)
				recPixels[i] = (unsigned char *)malloc(REC_W * REC_H * 4);
		ps5RecOn = 1;
		bool ok = true;
		while(ok){
			if(__atomic_load_n(&recIn, __ATOMIC_ACQUIRE) == recOut){
				usleep(2000);
				continue;
			}
			const unsigned char *px = recPixels[recOut % REC_SLOTS];
			// BT.709 video range, GL rows come bottom first
			for(int y = 0; y < REC_H; y++){
				const unsigned char *p = px + (REC_H - 1 - y) * REC_W * 4;
				unsigned char *o = yuv + y * REC_W;
				for(int x = 0; x < REC_W; x++)
					o[x] = 16 + ((47 * p[x*4] + 157 * p[x*4+1] + 16 * p[x*4+2] + 128) >> 8);
			}
			unsigned char *u = yuv + REC_W * REC_H, *v = u + REC_W * REC_H / 4;
			for(int y = 0; y < REC_H; y += 2){
				const unsigned char *a = px + (REC_H - 1 - y) * REC_W * 4, *b = a - REC_W * 4;
				for(int x = 0; x < REC_W; x += 2){
					int r = a[x*4] + a[x*4+4] + b[x*4] + b[x*4+4];
					int g = a[x*4+1] + a[x*4+5] + b[x*4+1] + b[x*4+5];
					int l = a[x*4+2] + a[x*4+6] + b[x*4+2] + b[x*4+6];
					*u++ = 128 + ((-26 * r - 87 * g + 112 * l + 512) >> 10);
					*v++ = 128 + ((112 * r - 102 * g - 10 * l + 512) >> 10);
				}
			}
			RecHead h = recHeads[recOut % REC_SLOTS];
			__atomic_store_n(&recOut, recOut + 1, __ATOMIC_RELEASE);
			ok = SendAll(c, &h, sizeof(h)) && SendAll(c, yuv, sizeof(yuv));
		}
		ps5RecOn = 0;
		close(c);
	}
	return NULL;
}

void
PS5_StartShotServer(void)
{
	pthread_t video;
	if(pthread_create(&video, NULL, VideoServer, NULL) == 0)
		pthread_detach(video);
	pthread_t thread;
	if(pthread_create(&thread, NULL, ShotServer, NULL) == 0)
		pthread_detach(thread);
}
#endif

// Called from main() once the working directory is the data folder.
// The log goes to logDir: the data folder for a payload, /download0 for an
// installed title (whose data folder /app0 is read-only).
static bool ps5LogOpen;
#ifdef REVC_PS5_TITLE
#define PS5_STAGE_IF_TITLE(s) PS5_Stage(s)
#else
#define PS5_STAGE_IF_TITLE(s)
#endif

static void
OpenLog(const char *logDir)
{
	snprintf(ps5LogPath, sizeof(ps5LogPath), "%s/revc.log", logDir);
	klog_printf("reVC: logging to %s\n", ps5LogPath);

	// Keep the previous run's log, it usually has the interesting crash.
	char old[520];
	snprintf(old, sizeof(old), "%s.old", ps5LogPath);
	rename(ps5LogPath, old);

	if(freopen(ps5LogPath, "w", stdout) == NULL){
#ifdef REVC_PS5_TITLE
		ps5OpenLogErrno = errno;
#endif
		klog_printf("reVC: cannot open %s: %s\n", ps5LogPath, strerror(errno));
	}else{
#ifdef REVC_PS5_TITLE
		ps5OpenLogErrno = 0;
#endif
		dup2(fileno(stdout), STDERR_FILENO);
	}
	setvbuf(stdout, NULL, _IOLBF, 0);
	setvbuf(stderr, NULL, _IONBF, 0);
#ifdef REVC_PS5_TITLE
	// dup2 onto descriptor 2 doesn't take in a title: librw's shader errors
	// go to stderr, so make it the log itself
	stderr = stdout;
#endif

	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = CrashHandler;
	sa.sa_flags = SA_SIGINFO | SA_RESETHAND;
	sigemptyset(&sa.sa_mask);
	int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
	for(int s : sigs)
		sigaction(s, &sa, NULL);
	ps5LogOpen = true;
}

#ifdef REVC_PS5_TITLE
// Runs from .preinit_array, before libc++'s and reVC's static constructors:
// open the log, install the crash handler and start the log server first, so
// even a crash during start-up can be read over the network.
// Debug builds of the title: when reVC exits, keep the process (and the log
// server) alive for two minutes so the reason can still be read.
static void
HoldAtExit(void)
{
	printf("reVC is exiting; holding 120 s so the log can be fetched (TCP 9030)\n");
	fflush(stdout);
	for(int i = 0; i < 120; i++)
		sleep(1);
}

// Hang finder: when no stage is reached for a while, the main thread is
// interrupted and lists the code addresses on its stack (offsets from main,
// like the crash report), so a hang can be located without a debugger.
static pthread_t ps5MainThread;

static void
StackDumpHandler(int sig)
{
	(void)sig;
	uintptr_t base = (uintptr_t)&main;
	volatile uintptr_t here = 0;
	uintptr_t *sp = (uintptr_t *)&here;
	RawLogf("\n*** main thread looks stuck after stage %d; main %p, code addresses on its stack:\n",
		ps5StageCount, (void *)base);
	int found = 0;
	for(int i = 0; i < 4096 && found < 40; i++) {
		uintptr_t v = sp[i];
		if(IsCodeAddress(v, base)) {
			RawLogf("***   %p  main%+lld\n", (void *)v, (long long)(v - base));
			found++;
		}
	}
}

extern "C" char revc_last_path[256];
volatile int ps5Frames, ps5Shown, ps5JoyId = -1;

// Sampling profiler, remote testing only (REVC_PROFILE=1 in revc_env.txt):
// each connection to TCP 9032 interrupts the main thread about 1000 times a
// second for 10 seconds and gets one line per sample: the interrupted address,
// then the code addresses on its stack, nearest first.
#define PROF_SAMPLES 12000
#define PROF_DEPTH 24
static uintptr_t (*profSamples)[PROF_DEPTH];
static volatile int profCount;

static void
ProfHandler(int, siginfo_t *, void *ucv)
{
	int n = profCount;
	if(profSamples == NULL || n >= PROF_SAMPLES || ucv == NULL)
		return;
	int savedErrno = errno;
	uintptr_t base = (uintptr_t)&main;
	uintptr_t *out = profSamples[n];
	out[0] = ((uintptr_t *)ucv)[0xe0 / 8];
	uintptr_t *sp = (uintptr_t *)((uintptr_t *)ucv)[0xf8 / 8];
	// also the system libraries (loaded at 32 GiB), where the waits are
	int d = 1;
	for(int i = 0; i < 700 && d < PROF_DEPTH; i++)
		if(IsCodeAddress(sp[i], base) || (sp[i] >= 0x800000000 && sp[i] < 0x810000000))
			out[d++] = sp[i];
	while(d < PROF_DEPTH)
		out[d++] = 0;
	profCount = n + 1;
	errno = savedErrno;
}

static void *
ProfServer(void *)
{
	int s = socket(AF_INET, SOCK_STREAM, 0);
	int one = 1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(REVC_PS5_LOG_PORT + 2);
	addr.sin_addr.s_addr = htonl(INADDR_ANY);
	if(s < 0 || bind(s, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(s, 1) != 0){
		printf("profiler: %s\n", strerror(errno));
		return NULL;
	}
	profSamples = (uintptr_t (*)[PROF_DEPTH])calloc(PROF_SAMPLES, sizeof(*profSamples));
	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = ProfHandler;
	sa.sa_flags = SA_SIGINFO | SA_RESTART;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGUSR1, &sa, NULL);
	printf("profiler on TCP port %d\n", REVC_PS5_LOG_PORT + 2);
	for(;;){
		int c = accept(s, NULL, NULL);
		if(c < 0)
			continue;
		char line[PROF_DEPTH * 18 + 8];
		profCount = 0;
		int frames = ps5Shown;
		for(int i = 0; i < 10000; i++){
			pthread_kill(ps5MainThread, SIGUSR1);
			usleep(1000);
		}
		int n = profCount;
		snprintf(line, sizeof(line), "main %llx samples %d frames %d\n", (unsigned long long)(uintptr_t)&main, n, ps5Shown - frames);
		send(c, line, strlen(line), 0);
		for(int i = 0; i < n; i++){
			int len = 0;
			for(int d = 0; d < PROF_DEPTH && profSamples[i][d]; d++)
				len += snprintf(line + len, sizeof(line) - len, "%llx ", (unsigned long long)profSamples[i][d]);
			line[len++] = '\n';
			if(send(c, line, len, 0) < 0)
				break;
		}
		close(c);
	}
	return NULL;
}

extern "C" void revc_fast_tls_init(void);

// Test switches: KEY=VALUE lines in /app0/revc_env.txt.
static void
LoadTestEnv(void)
{
	FILE *f = fopen("/app0/revc_env.txt", "r");
	if(f == NULL)
		return;
	char line[256];
	while(fgets(line, sizeof(line), f)){
		line[strcspn(line, "\r\n")] = '\0';
		char *eq = strchr(line, '=');
		if(eq == NULL || eq == line)
			continue;
		*eq = '\0';
		setenv(line, eq + 1, 1);
		printf("env: %s=%s\n", line, eq + 1);
	}
	fclose(f);
	const char *prof = getenv("REVC_PROFILE");
	pthread_t thread;
	if(prof && prof[0] == '1' && pthread_create(&thread, NULL, ProfServer, NULL) == 0)
		pthread_detach(thread);
}

static void *
Watchdog(void *)
{
	int last = -1, still = 0, dumps = 0, seconds = 0;
	for(;;) {
		sleep(1);
		if(++seconds % 5 == 0)
			RawLogf("\n[alive] %d s, stage %d, frames %d, pad %d, last file %s\n", seconds, ps5StageCount,
				ps5Shown, ps5JoyId, revc_last_path);
		int n = ps5StageCount;
		if(n != last) {
			last = n;
			still = 0;
			continue;
		}
		if(++still == 20 && dumps < 4 && ps5Frames == 0) {
			dumps++;
			still = 0;
			pthread_kill(ps5MainThread, SIGUSR2);
		}
	}
	return NULL;
}

static void
PS5_TitleEarlyInit(void)
{
	ps5MainThread = pthread_self();
	signal(SIGUSR2, StackDumpHandler);
	mkdir(REVC_PS5_WRITE_DIR, 0755);
	OpenLog(REVC_PS5_WRITE_DIR);
	setvbuf(stdout, NULL, _IONBF, 0);
	printf("reVC title starting (log opened before static constructors)\n");
	atexit(HoldAtExit);
	signal(SIGPIPE, SIG_IGN); // a PC hanging up must not kill the game
	pthread_t thread;
	if(pthread_create(&thread, NULL, LogServer, NULL) == 0)
		pthread_detach(thread);
	else
		printf("log server: pthread_create failed\n");
	PS5_Stage("preinit: log server started");
	if(pthread_create(&thread, NULL, Watchdog, NULL) == 0)
		pthread_detach(thread);
	// Give the PC a moment to connect before static constructors run.
	for(int i = 0; i < 20; i++)
		usleep(100000);
	PS5_Stage("preinit done, running static constructors");
}
__attribute__((section(".preinit_array"), used))
static void (*const ps5TitlePreinit)(void) = PS5_TitleEarlyInit;
#endif

void
PS5_InitDiagnostics(const char *dataDir, const char *logDir)
{
	if(!ps5LogOpen)
		OpenLog(logDir);
	printf("main() reached\n");

	time_t now = time(NULL);
	char cwd[512];
	printf("reVC PS5 build " __DATE__ " " __TIME__ ", started %s", ctime(&now));
#ifdef REVC_PS5_TITLE
	PS5_Stage("diagnostics: getcwd");
	const char *cwdp = getcwd(cwd, sizeof(cwd)) ? cwd : "?";
	PS5_Stage("diagnostics: getcwd done");
	printf("data dir %s, cwd %s\n", dataDir, cwdp);
	PS5_Stage("diagnostics: header printed");
	revc_fast_tls_init();
	LoadTestEnv();
#else
	printf("data dir %s, cwd %s, main at %p\n", dataDir, getcwd(cwd, sizeof(cwd)) ? cwd : "?", (void *)&main);
#endif

#ifdef REVC_PS5_TITLE
	printf("Running as an installed title: graphics from the ps5-opengl SDK, saves in %s\n", logDir);
#else
	printf("Runtime libraries (LD_LIBRARY_PATH=%s):\n", getenv("LD_LIBRARY_PATH") ? getenv("LD_LIBRARY_PATH") : "");
	Check("/user/homebrew/lib/libGL.so.1", "Mesa OpenGL, deploy.sh libs");
	Check("/user/homebrew/lib/libEGL.so.1", "Mesa EGL (SDL makes the GL context with it), deploy.sh libs");
	Check("/user/homebrew/lib/libGLESv2.so.2", "Mesa GLES, deploy.sh libs");
	Check("/user/homebrew/lib/libgallium-26.2.0.so", "Mesa driver, deploy.sh libs");
	Check("/user/homebrew/lib/libvulkan.so.1", "RADV, deploy.sh libs");
#endif

	PS5_STAGE_IF_TITLE("diagnostics: checking game files");
	printf("Game files:\n");
	Check("data/default.dat", "copy your GTA VC folder here");
	Check("data/gta_vc.dat", "copy your GTA VC folder here");
	Check("models/gta3.img", "copy your GTA VC folder here");
	Check("models/fonts.txd", "copy your GTA VC folder here");
	Check("TEXT/american.gxt", "reVC gamefiles");
#ifdef REVC_PS5_TITLE
	Check("DATA/MAPS/oceandn/oceandn.IDE", "oceandN.ide: run deploy.ps1 <ip> titleindex");
	{
		int n = 0;
		if(DIR *d = opendir("data/maps")) {
			while(readdir(d))
				n++;
			closedir(d);
		}
		printf("  folder listing: %d entries in data/maps\n", n);
	}
#endif
	Check("audio", "game audio, optional for a first test");
	if(Exists("TEXT/turkish.gxt"))
		printf("  ok       TEXT/turkish.gxt (Turkish available)\n");
#ifndef REVC_PS5_TITLE
	ProbeGpuMemory();
#endif
	PS5_STAGE_IF_TITLE("diagnostics done");
	printf("----\n");
}

#endif
