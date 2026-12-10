/*
 * getcwd() crashes inside a title (page fault in libc, seen on firmware
 * 13.60 with the game folder mounted by ShadowMountPlus), and libc's
 * realpath() calls it for relative paths. The title tracks its working
 * directory itself instead: chdir, getcwd and realpath are linked with
 * --wrap to these versions.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define REVC_PATH_MAX 1024

int __real_chdir(const char *path);
int __real_stat(const char *path, struct stat *st);

static char revc_cwd[REVC_PATH_MAX] = "/app0";

/* Make an absolute, normalised path ("." and ".." removed) from path. */
static int revc_absolute(const char *path, char *out, size_t size)
{
	char tmp[REVC_PATH_MAX * 2];
	if(path == NULL || path[0] == '\0'){
		errno = ENOENT;
		return -1;
	}
	if(path[0] == '/'){
		if(strlen(path) >= sizeof(tmp)) { errno = ENAMETOOLONG; return -1; }
		strcpy(tmp, path);
	}else{
		if(strlen(revc_cwd) + 1 + strlen(path) >= sizeof(tmp)) { errno = ENAMETOOLONG; return -1; }
		strcpy(tmp, revc_cwd);
		strcat(tmp, "/");
		strcat(tmp, path);
	}

	/* the game writes Windows paths ("/app0\\TEXT\\") */
	for(char *c = tmp; *c; c++)
		if(*c == '\\')
			*c = '/';

	size_t len = 0;
	out[0] = '\0';
	char *save = NULL;
	for(char *part = strtok_r(tmp, "/", &save); part; part = strtok_r(NULL, "/", &save)){
		if(strcmp(part, ".") == 0)
			continue;
		if(strcmp(part, "..") == 0){
			while(len > 0 && out[len - 1] != '/')
				len--;
			if(len > 0)
				len--;
			out[len] = '\0';
			continue;
		}
		size_t n = strlen(part);
		if(len + 1 + n + 1 > size) { errno = ENAMETOOLONG; return -1; }
		out[len++] = '/';
		memcpy(out + len, part, n);
		len += n;
		out[len] = '\0';
	}
	if(len == 0){
		if(size < 2) { errno = ENAMETOOLONG; return -1; }
		strcpy(out, "/");
	}
	return 0;
}

static void revc_fixcase(char *abs);

/* A title may not change its working directory (chdir fails with EPERM),
 * so the directory only exists here: every wrapped path call resolves
 * relative paths against it. */
int __wrap_chdir(const char *path)
{
	char abs[REVC_PATH_MAX];
	struct stat st;
	if(revc_absolute(path, abs, sizeof(abs)) != 0)
		return -1;
	revc_fixcase(abs);
	if(__real_stat(abs, &st) != 0){
		fprintf(stdout, "\nchdir %s (asked %s) failed: errno %d\n", abs, path, errno);
		return -1;
	}
	if(!S_ISDIR(st.st_mode)){
		errno = ENOTDIR;
		return -1;
	}
	strcpy(revc_cwd, abs);
	return 0;
}

char *__wrap_getcwd(char *buf, size_t size)
{
	size_t n = strlen(revc_cwd) + 1;
	if(buf == NULL){
		buf = malloc(size > n ? size : n);
		if(buf == NULL)
			return NULL;
		size = size > n ? size : n;
	}
	if(size < n){
		errno = ERANGE;
		return NULL;
	}
	memcpy(buf, revc_cwd, n);
	return buf;
}

/* Symlinks aren't resolved: a title's folders have none. */
char *__wrap_realpath(const char *path, char *resolved)
{
	char abs[REVC_PATH_MAX];
	struct stat st;
	if(revc_absolute(path, abs, sizeof(abs)) != 0)
		return NULL;
	if(stat(abs, &st) != 0)
		return NULL;
	if(resolved == NULL){
		resolved = malloc(strlen(abs) + 1);
		if(resolved == NULL)
			return NULL;
	}
	strcpy(resolved, abs);
	return resolved;
}

/* Relative paths don't resolve reliably in the title either (a stat of
 * "data/default.dat" failed after chdir("/app0")), so every path call reVC
 * makes is turned into an absolute one first. */
#include <stdarg.h>
#include <stdio.h>
#include <dirent.h>
#include <strings.h>
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>

#define REVC_O_CREAT 0x0200 /* FreeBSD */

static DIR *revc_opendir_abs(const char *abs);
struct dirent *__wrap_readdir(DIR *dir);
int __wrap_closedir(DIR *dir);
int __real_open(const char *path, int flags, ...);

/* The game asks for files in any case ("AMERICAN.GXT" for american.gxt) and
 * the console's file system is case-sensitive: each part of the path that
 * doesn't exist as written gets the case the folder really has. Only the
 * case changes, so this works in place. */
static int revc_fixcase_logged;

/* Tries the part as all lower case, all upper case and Capitalised. */
static int revc_try_variants(char *abs, char *part)
{
	struct stat st;
	size_t n = strlen(part);
	char orig[256];
	if(n >= sizeof(orig))
		return 0;
	memcpy(orig, part, n + 1);
	const char *dot = strrchr(orig, '.');
	size_t ext = dot ? (size_t)(dot - orig) : n;
	for(int v = 0; v < 5; v++){
		for(size_t i = 0; i < n; i++){
			char c = orig[i];
			/* lower, UPPER, Capitalised, NAME.ext, name.EXT */
			int upper = v == 1 || (v == 2 && i == 0) || (v == 3 && i < ext) || (v == 4 && i >= ext);
			if(upper && c >= 'a' && c <= 'z') c -= 32;
			if(!upper && c >= 'A' && c <= 'Z') c += 32;
			part[i] = c;
		}
		if(__real_stat(abs, &st) == 0)
			return 1;
	}
	memcpy(part, orig, n + 1);
	return 0;
}

/* Exact names of the files in the title folder, one path per line, written by
 * `deploy.ps1 <ip> titleindex`. Guessing the case can't find names such as
 * data/maps/oceandn/oceandN.ide. */
#define REVC_INDEX_ROOT "/app0/"
static char *revc_index;
static pthread_once_t revc_index_once = PTHREAD_ONCE_INIT;

static void revc_index_load(void)
{
	struct stat st;
	int fd = __real_open(REVC_INDEX_ROOT "revc_files.txt", O_RDONLY, 0);
	if(fd < 0){
		fprintf(stdout, "\nfile index: none (errno %d)\n", errno);
		return;
	}
	if(fstat(fd, &st) == 0 && st.st_size > 0){
		char *buf = malloc((size_t)st.st_size + 1);
		size_t len = 0;
		ssize_t r;
		while(buf && len < (size_t)st.st_size && (r = read(fd, buf + len, (size_t)st.st_size - len)) > 0)
			len += (size_t)r;
		if(buf){
			buf[len] = '\0';
			revc_index = buf;
		}
		fprintf(stdout, "\nfile index: %zu bytes\n", len);
	}
	close(fd);
}

/* Gives abs the case the index has for it; 0 if it isn't listed. */
static int revc_index_fix(char *abs)
{
	size_t root = strlen(REVC_INDEX_ROOT);
	if(strncmp(abs, REVC_INDEX_ROOT, root) != 0)
		return 0;
	pthread_once(&revc_index_once, revc_index_load);
	char *rel = abs + root;
	size_t n = strlen(rel);
	if(revc_index == NULL || n == 0)
		return 0;
	for(const char *line = revc_index; *line; ){
		size_t len = strcspn(line, "\r\n");
		/* the path itself, or a folder on the way to a listed file */
		if(len >= n && (len == n || line[n] == '/') && strncasecmp(line, rel, n) == 0){
			memcpy(rel, line, n);
			return 1;
		}
		line += len;
		line += strspn(line, "\r\n");
	}
	return 0;
}

static void revc_fixcase(char *abs)
{
	struct stat st;
	if(abs[0] != '/' || __real_stat(abs, &st) == 0)
		return;
	if(revc_index_fix(abs) && __real_stat(abs, &st) == 0)
		return;
	char *part = abs + 1;
	while(*part){
		char *end = strchr(part, '/');
		if(end) *end = '\0';
		if(__real_stat(abs, &st) != 0 && !revc_try_variants(abs, part)){
			/* list the folder holding this part */
			char *slash = part - 1;
			*slash = '\0';
			DIR *d = revc_opendir_abs(abs[0] ? abs : "/");
			*slash = '/';
			int found = 0, entries = 0;
			char seen[160] = "";
			if(d){
				struct dirent *e;
				size_t n = strlen(part);
				while((e = __wrap_readdir(d)) != NULL){
					if(entries++ < 6 && strlen(seen) + strlen(e->d_name) + 3 < sizeof(seen)){
						strcat(seen, e->d_name);
						strcat(seen, ", ");
					}
					if(strlen(e->d_name) == n && strcasecmp(e->d_name, part) == 0){
						memcpy(part, e->d_name, n);
						found = 1;
						break;
					}
				}
				__wrap_closedir(d);
			}
			if(!found){
				if(end) *end = '/';
				if(revc_fixcase_logged++ < 400)
					fprintf(stdout, "\npath: no match for %s (%s, %d entries: %s)\n",
						abs, d ? "folder listed" : "folder not readable", entries, seen);
				return;
			}
		}
		if(!end)
			return;
		*end = '/';
		part = end + 1;
	}
}

/* the last path a file call used, for the log's heartbeat */
char revc_last_path[256];

#define REVC_ABS(path, buf) \
	const char *path##_abs = path; \
	char buf[REVC_PATH_MAX]; \
	if(path && path[0] != '\0' && revc_absolute(path, buf, sizeof(buf)) == 0){ \
		revc_fixcase(buf); \
		path##_abs = buf; \
	} \
	if(path##_abs) strncpy(revc_last_path, path##_abs, sizeof(revc_last_path) - 1)

int __real_open(const char *path, int flags, ...);
FILE *__real_fopen(const char *path, const char *mode);
FILE *__real_freopen(const char *path, const char *mode, FILE *f);
int __real_lstat(const char *path, struct stat *st);
int __real_access(const char *path, int mode);
int __real_mkdir(const char *path, mode_t mode);
int __real_rmdir(const char *path);
int __real_unlink(const char *path);
int __real_remove(const char *path);
int __real_rename(const char *from, const char *to);

int __wrap_open(const char *path, int flags, ...)
{
	int mode = 0;
	if(flags & REVC_O_CREAT){
		va_list ap;
		va_start(ap, flags);
		mode = va_arg(ap, int);
		va_end(ap);
	}
	REVC_ABS(path, b);
	return __real_open(path_abs, flags, mode);
}
FILE *__wrap_fopen(const char *path, const char *mode)
{
	REVC_ABS(path, b);
	FILE *f = __real_fopen(path_abs, mode);
	if(f == NULL && mode && mode[0] == 'r' && revc_fixcase_logged++ < 400)
		fprintf(stdout, "\nfopen %s (asked %s, cwd %s) failed: errno %d\n", path_abs, path, revc_cwd, errno);
	return f;
}
FILE *__wrap_freopen(const char *path, const char *mode, FILE *f) { REVC_ABS(path, b); return __real_freopen(path_abs, mode, f); }
int __wrap_stat(const char *path, struct stat *st) { REVC_ABS(path, b); return __real_stat(path_abs, st); }
int __wrap_lstat(const char *path, struct stat *st) { REVC_ABS(path, b); return __real_lstat(path_abs, st); }
int __wrap_access(const char *path, int mode) { REVC_ABS(path, b); return __real_access(path_abs, mode); }
int __wrap_mkdir(const char *path, mode_t mode) { REVC_ABS(path, b); return __real_mkdir(path_abs, mode); }
int __wrap_rmdir(const char *path) { REVC_ABS(path, b); return __real_rmdir(path_abs); }
int __wrap_unlink(const char *path) { REVC_ABS(path, b); return __real_unlink(path_abs); }
int __wrap_remove(const char *path) { REVC_ABS(path, b); return __real_remove(path_abs); }
int __wrap_rename(const char *from, const char *to)
{
	REVC_ABS(from, b1);
	REVC_ABS(to, b2);
	return __real_rename(from_abs, to_abs);
}

/* libc's opendir fails on every folder in a title (seen on /app0 and
 * /download0), so folders are read with open + getdents directly. The DIR
 * handed out is our own structure: opendir, readdir and closedir are all
 * wrapped, so nothing else looks inside it. */
extern int revc_getdents(int fd, char *buf, int nbytes) __asm__("getdents");

#define REVC_DIR_MAGIC 0x52455644 /* "REVD" */

struct revc_dir {
	int magic;
	int fd;
	int pos, len;
	struct dirent ent;
	char buf[65536]; /* the game folder has 64 KiB blocks; a smaller buffer reads nothing */
};

static DIR *revc_opendir_abs(const char *abs)
{
	int fd = __real_open(abs, O_RDONLY | O_DIRECTORY, 0);
	if(fd < 0)
		return NULL;
	struct revc_dir *d = calloc(1, sizeof(*d));
	if(d == NULL){
		close(fd);
		errno = ENOMEM;
		return NULL;
	}
	d->magic = REVC_DIR_MAGIC;
	d->fd = fd;
	return (DIR *)d;
}

DIR *__wrap_opendir(const char *path)
{
	REVC_ABS(path, b);
	DIR *d = revc_opendir_abs(path_abs);
	if(d == NULL && revc_fixcase_logged++ < 400)
		fprintf(stdout, "\nopendir %s failed: errno %d\n", path_abs, errno);
	return d;
}

struct dirent *__wrap_readdir(DIR *dir)
{
	struct revc_dir *d = (struct revc_dir *)dir;
	if(d == NULL || d->magic != REVC_DIR_MAGIC){
		errno = EBADF;
		return NULL;
	}
	for(;;){
		if(d->pos >= d->len){
			d->len = revc_getdents(d->fd, d->buf, sizeof(d->buf));
			d->pos = 0;
			if(d->len < 0 && revc_fixcase_logged++ < 400)
				fprintf(stdout, "\ngetdents failed: errno %d\n", errno);
			if(d->len <= 0)
				return NULL;
		}
		struct dirent *e = (struct dirent *)(d->buf + d->pos);
		if(e->d_reclen == 0){
			d->len = 0;
			return NULL;
		}
		d->pos += e->d_reclen;
		if(e->d_fileno == 0)
			continue;
		memcpy(&d->ent, e, e->d_reclen < sizeof(d->ent) ? e->d_reclen : sizeof(d->ent));
		return &d->ent;
	}
}

int __wrap_closedir(DIR *dir)
{
	struct revc_dir *d = (struct revc_dir *)dir;
	if(d == NULL || d->magic != REVC_DIR_MAGIC){
		errno = EBADF;
		return -1;
	}
	close(d->fd);
	d->magic = 0;
	free(d);
	return 0;
}
