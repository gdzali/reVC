/* Starts the installed reVC title (PPSA97300) as if picked on the home
 * screen, so a test run doesn't need someone at the console. Sent to the
 * ELF loader like any payload: it launches the title and exits. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef struct {
	uint32_t size;
	uint32_t user_id;
	uint32_t app_opt;
	uint64_t crash_report;
	uint32_t check_flag;
} LncAppParam;

int sceUserServiceInitialize(void *params);
int sceUserServiceGetForegroundUser(int *user_id);
int sceLncUtilInitialize(void);
int sceLncUtilLaunchApp(const char *title_id, const char **argv, LncAppParam *param);
int sceLncUtilGetAppId(const char *title_id);
int sceLncUtilKillApp(int app_id);
int sceKernelSendNotificationRequest(int, void *, size_t, int);

int main(int argc, char **argv)
{
	const char *title = argc > 1 ? argv[1] : "PPSA97300";
	int user = -1;

	sceUserServiceInitialize(NULL);
	sceUserServiceGetForegroundUser(&user);
	sceLncUtilInitialize();

	/* a copy still running (or held after a crash) is stopped first */
	int app = sceLncUtilGetAppId(title);
	if(app > 0){
		printf("launch-revc: stopping running %s (app id 0x%x)\n", title, app);
		sceLncUtilKillApp(app);
		sleep(2);
	}

#ifdef KILL_ONLY
	/* kill-revc.elf: only stop it (eboot.bin can't be replaced while it runs) */
	printf("launch-revc: %s stopped\n", title);
	return 0;
#endif
	LncAppParam param;
	memset(&param, 0, sizeof(param));
	param.size = sizeof(param);
	param.user_id = (uint32_t)user;
	int r = sceLncUtilLaunchApp(title, NULL, &param);
	printf("launch-revc: launching %s for user 0x%x returned 0x%x\n", title, user, r);
	return r < 0 ? 1 : 0;
}
