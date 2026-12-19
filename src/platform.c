//
//   platform.c
//
//   Per-platform start-up. On Android: send stderr to logcat, set the SDL
//   hints a phone game wants, and unpack the game data from the APK into
//   the app's private storage (the game reads it with plain fopen), which
//   also becomes the working directory for the save file and settings.
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "platform.h"

#ifdef __ANDROID__
#include <unistd.h>
#include <pthread.h>
#include <sys/stat.h>
#include <android/log.h>
#include <jni.h>

static int log_pipe[2];

static void *LogThread(void *arg)
{
	char buf[1024];
	ssize_t n;
	(void)arg;
	while ((n = read(log_pipe[0], buf, sizeof(buf) - 1)) > 0) {
		buf[n] = 0;
		if (n > 0 && buf[n - 1] == '\n') buf[n - 1] = 0;
		__android_log_write(ANDROID_LOG_INFO, "meritous", buf);
	}
	return NULL;
}

static void RedirectStderr()
{
	pthread_t t;
	setvbuf(stderr, NULL, _IOLBF, 0);
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (pipe(log_pipe) != 0) return;
	dup2(log_pipe[1], 1);
	dup2(log_pipe[1], 2);
	if (pthread_create(&t, NULL, LogThread, NULL) == 0) pthread_detach(t);
}

static char *ReadAsset(const char *name, size_t *len)
{
	SDL_RWops *rw = SDL_RWFromFile(name, "rb");
	Sint64 sz;
	char *buf;
	if (!rw) return NULL;
	sz = SDL_RWsize(rw);
	if (sz < 0) { SDL_RWclose(rw); return NULL; }
	buf = malloc((size_t)sz + 1);
	if (!buf) { SDL_RWclose(rw); return NULL; }
	if (sz > 0 && SDL_RWread(rw, buf, 1, (size_t)sz) != (size_t)sz) {
		free(buf);
		SDL_RWclose(rw);
		return NULL;
	}
	buf[sz] = 0;
	SDL_RWclose(rw);
	if (len) *len = (size_t)sz;
	return buf;
}

static char *ReadLocal(const char *name)
{
	FILE *f = fopen(name, "rb");
	long sz;
	char *buf;
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	buf = malloc(sz + 1);
	if (buf && fread(buf, 1, sz, f) != (size_t)sz) { free(buf); buf = NULL; }
	if (buf) buf[sz] = 0;
	fclose(f);
	return buf;
}

static void MakeDirs(const char *path)
{
	char tmp[512];
	char *p;
	snprintf(tmp, sizeof(tmp), "%s", path);
	for (p = tmp + 1; *p; p++) {
		if (*p == '/') {
			*p = 0;
			mkdir(tmp, 0755);
			*p = '/';
		}
	}
}

/* The build writes assets/dat/manifest.txt: one "stamp path" line per file.
   Unpack everything when it differs from the copy unpacked last time. */
static void ExtractAssets()
{
	char *manifest, *local, *line, *save;
	int count = 0, failed = 0;

	manifest = ReadAsset("dat/manifest.txt", NULL);
	if (!manifest) {
		fprintf(stderr, "meritous: no asset manifest in the APK\n");
		return;
	}
	local = ReadLocal("dat/manifest.txt");
	if (local && !strcmp(local, manifest)) {
		free(local);
		free(manifest);
		return;
	}
	free(local);

	for (line = strtok_r(manifest, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
		char *path = strchr(line, ' ');
		char *data;
		size_t len = 0;
		FILE *f;
		if (!path) continue;
		path++;
		if (!strcmp(path, "dat/manifest.txt")) continue;
		data = ReadAsset(path, &len);
		if (!data) { failed++; continue; }
		MakeDirs(path);
		f = fopen(path, "wb");
		if (f) {
			if (fwrite(data, 1, len, f) != len) failed++;
			fclose(f);
			count++;
		} else {
			failed++;
		}
		free(data);
	}
	free(manifest);

	if (!failed) {
		/* written last: a half-finished unpack is redone next launch */
		size_t len = 0;
		char *m = ReadAsset("dat/manifest.txt", &len);
		FILE *f = fopen("dat/manifest.txt", "wb");
		if (f && m) fwrite(m, 1, len, f);
		if (f) fclose(f);
		free(m);
	}
	fprintf(stderr, "meritous: unpacked %d data files (%d failed)\n", count, failed);
}
#endif

void Platform_Quit()
{
#ifdef __ANDROID__
	/* Ask the activity to finish, give the UI thread a moment to start
	   closing it, and end the process. (Pumping SDL events here would
	   block: SDL holds this thread while the activity is paused.) */
	JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
	jobject act = (jobject)SDL_AndroidGetActivity();
	if (env && act) {
		jclass cls = (*env)->GetObjectClass(env, act);
		jmethodID finish = (*env)->GetMethodID(env, cls, "finishAndRemoveTask", "()V");
		if (finish) (*env)->CallVoidMethod(env, act, finish);
		(*env)->DeleteLocalRef(env, cls);
		(*env)->DeleteLocalRef(env, act);
		SDL_Delay(300);
	}
	exit(0);
#else
	SDL_Quit();
	exit(0);
#endif
}

void Platform_Init()
{
#ifdef __ANDROID__
	const char *dir;
	RedirectStderr();
	SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
	SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
	SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
	SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "1");
	dir = SDL_AndroidGetInternalStoragePath();
	if (dir && chdir(dir) == 0) {
		fprintf(stderr, "meritous: data directory %s\n", dir);
	} else {
		fprintf(stderr, "meritous: cannot enter internal storage: %s\n", SDL_GetError());
	}
	ExtractAssets();
#endif
}
