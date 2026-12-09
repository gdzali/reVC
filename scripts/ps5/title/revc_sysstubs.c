/*
 * Imports a game title can't have. A title that imports from a module the
 * console doesn't hand to games (libkernel_sys, libSceKeyboard,
 * libSceImeDialog) is refused at launch (CE-108255-1, before any code runs),
 * so these are defined here instead and never imported.
 */
#include <errno.h>
#include <stddef.h>
#include <sys/types.h>

#define REVC_AT_FDCWD (-100)      /* FreeBSD's AT_FDCWD */
#define REVC_AT_REMOVEDIR 0x800   /* FreeBSD's AT_REMOVEDIR */

int open(const char *path, int flags, ...);
int unlink(const char *path);
int rmdir(const char *path);

/* libc++'s std::filesystem: the *at() calls only for the current directory
 * or absolute paths, which is all reVC's start-up needs. */
int openat(int dirfd, const char *path, int flags, ...)
{
	if(dirfd == REVC_AT_FDCWD || (path && path[0] == '/'))
		return open(path, flags, 0666);
	errno = ENOSYS;
	return -1;
}

int unlinkat(int dirfd, const char *path, int flags)
{
	if(dirfd == REVC_AT_FDCWD || (path && path[0] == '/'))
		return (flags & REVC_AT_REMOVEDIR) ? rmdir(path) : unlink(path);
	errno = ENOSYS;
	return -1;
}

int fchmodat(int dirfd, const char *path, mode_t mode, int flags) { (void)dirfd; (void)path; (void)mode; (void)flags; return 0; }
long pathconf(const char *path, int name) { (void)path; (void)name; errno = EINVAL; return -1; }
ssize_t readlink(const char *path, char *buf, size_t size) { (void)path; (void)buf; (void)size; errno = EINVAL; return -1; }
int link(const char *from, const char *to) { (void)from; (void)to; errno = ENOSYS; return -1; }
int symlink(const char *from, const char *to) { (void)from; (void)to; errno = ENOSYS; return -1; }

/* SDL's keyboard and on-screen keyboard: the DualSense is the only input. */
#define REVC_SCE_ERROR ((int)0x80020003)
int sceKeyboardInit(void) { return REVC_SCE_ERROR; }
int sceKeyboardOpen(int user, int type, int index, void *param) { (void)user; (void)type; (void)index; (void)param; return REVC_SCE_ERROR; }
int sceKeyboardClose(int handle) { (void)handle; return 0; }
int sceKeyboardReadState(int handle, void *data) { (void)handle; (void)data; return REVC_SCE_ERROR; }
int sceImeDialogInit(const void *param, void *extended) { (void)param; (void)extended; return REVC_SCE_ERROR; }
int sceImeDialogGetStatus(void) { return 0; }
int sceImeDialogGetResult(void *result) { (void)result; return REVC_SCE_ERROR; }
int sceImeDialogTerm(void) { return 0; }
