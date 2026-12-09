/* libc functions reVC (or SDL/OpenAL) imports that the title's libc doesn't
 * export. An import nobody provides resolves to a bad address and the title
 * crashes on the first call (statvfs in CdStreamInit was the third one), so
 * these are defined here instead. */
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/statvfs.h>

/* Only used by CdStreamInit for the block size; 2048 keeps plain reads. */
int statvfs(const char *path, struct statvfs *st)
{
	(void)path;
	memset(st, 0, sizeof(*st));
	st->f_bsize = 2048;
	st->f_frsize = 2048;
	st->f_namemax = 255;
	return 0;
}

DIR *fdopendir(int fd)
{
	(void)fd;
	errno = ENOSYS;
	return NULL;
}

void syslog(int prio, const char *fmt, ...) { (void)prio; (void)fmt; }

/* getc()'s slow path: the macro already took one from _r. */
int __srget(FILE *fp)
{
	unsigned char c;
	fp->_r = 0;
	return fread(&c, 1, 1, fp) == 1 ? c : EOF;
}

/* A small environment of our own. */
#define REVC_ENV_MAX 32
static char *revc_env[REVC_ENV_MAX];

static int revc_env_find(const char *name, size_t n)
{
	for(int i = 0; i < REVC_ENV_MAX; i++)
		if(revc_env[i] && strncmp(revc_env[i], name, n) == 0 && revc_env[i][n] == '=')
			return i;
	return -1;
}

char *getenv(const char *name)
{
	if(name == NULL)
		return NULL;
	int i = revc_env_find(name, strlen(name));
	return i < 0 ? NULL : revc_env[i] + strlen(name) + 1;
}

int setenv(const char *name, const char *value, int overwrite)
{
	if(name == NULL || name[0] == '\0' || strchr(name, '=')){
		errno = EINVAL;
		return -1;
	}
	size_t n = strlen(name);
	int i = revc_env_find(name, n);
	if(i >= 0 && !overwrite)
		return 0;
	char *s = malloc(n + strlen(value) + 2);
	if(s == NULL){
		errno = ENOMEM;
		return -1;
	}
	strcpy(s, name);
	s[n] = '=';
	strcpy(s + n + 1, value);
	if(i < 0)
		for(i = 0; i < REVC_ENV_MAX && revc_env[i]; i++);
	if(i >= REVC_ENV_MAX){
		free(s);
		errno = ENOMEM;
		return -1;
	}
	free(revc_env[i]);
	revc_env[i] = s;
	return 0;
}

int unsetenv(const char *name)
{
	if(name == NULL)
		return 0;
	int i = revc_env_find(name, strlen(name));
	if(i >= 0){
		free(revc_env[i]);
		revc_env[i] = NULL;
	}
	return 0;
}
