/*
 * getcwd() crashes inside a title (page fault in libc, seen on firmware
 * 13.60 with the game folder mounted by ShadowMountPlus), and libc's
 * realpath() calls it for relative paths. The title tracks its working
 * directory itself instead: chdir, getcwd and realpath are linked with
 * --wrap to these versions.
 */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define REVC_PATH_MAX 1024

int __real_chdir(const char *path);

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

int __wrap_chdir(const char *path)
{
	char abs[REVC_PATH_MAX];
	if(revc_absolute(path, abs, sizeof(abs)) != 0)
		return -1;
	int r = __real_chdir(abs);
	if(r == 0)
		strcpy(revc_cwd, abs);
	return r;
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
