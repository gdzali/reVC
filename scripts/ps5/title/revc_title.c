/*
 * reVC as an installed PS5 title: the pieces the native-app boilerplate and
 * the ps5-opengl SDK expect from the application.
 */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* The SDK's app_heap.c serves malloc from one process-lifetime heap. Vice City
 * streams the city through it, so reserve far more than the SDK's 128 MiB
 * default; app_heap.c retries smaller sizes if the mapping fails. */
const size_t ps5_opengl_heap_size = 1024u * 1024u * 1024u;

int sceSystemServiceLoadExec(const char *path, const char **args);
int sceKernelUsleep(uint32_t microseconds);

/* main() returned: leave through the shell like a title must (libc exit()
 * is a payload import and is not available to a title). */
__attribute__((noreturn)) void catchReturnFromMain(int status)
{
	printf("[reVC] main returned %d; holding 120 s so the log can be fetched, then closing\n", status);
	fflush(NULL);
	for(int i = 0; i < 1200; i++)
		sceKernelUsleep(100000);
	sceSystemServiceLoadExec("exit", NULL);
	for(;;)
		sceKernelUsleep(100000);
}

/* Mesa's GL dispatch uses a TLS variable whose init function the static SDK
 * leaves to the application. */
void revc_glapi_tls_context_init(void) __asm__("_ZTH23_mesa_glapi_tls_Context");
void revc_glapi_tls_context_init(void) {}

__attribute__((noreturn)) void __assert(const char *function, const char *file, int line, const char *expression)
{
	fprintf(stderr, "assertion failed: %s (%s:%d, %s)\n", expression, file, line, function);
	fflush(NULL);
	abort();
}

/* libc pieces Mesa references that a title does not have. */
int mkstemps(char *name, int suffix) { (void)name; (void)suffix; errno = ENOSYS; return -1; }
void openlog(const char *ident, int option, int facility) { (void)ident; (void)option; (void)facility; }
FILE *popen(const char *command, const char *mode) { (void)command; (void)mode; errno = ENOSYS; return NULL; }
int pclose(FILE *stream) { (void)stream; errno = ENOSYS; return -1; }

/* libc++abi registers thread_local destructors here; the title runtime has no
 * export for it. They are skipped: reVC's threads live as long as the game. */
int __cxa_thread_atexit_impl(void (*dtor)(void *), void *obj, void *dso)
{
	(void)dtor; (void)obj; (void)dso;
	return 0;
}
