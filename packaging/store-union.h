/* Rootless overlayfs is unavailable inside this NixOS appimage-run FHS
 * environment. Build the same union using private bind mounts so bundled
 * dependencies take precedence while host graphics-driver closures survive.
 * All destinations live under AppRun's private tmpfs, never the host store.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

static void cald_store_error(const char *path)
{
    fprintf(stderr, "CALD3 AppRun: %s: %s\n", path, strerror(errno));
    exit(127);
}

static void cald_bind_store_entries(const char *source, const char *destination)
{
    DIR *directory = opendir(source);
    if (!directory) cald_store_error(source);
    struct dirent *entry;
    while ((entry = readdir(directory))) {
        if (entry->d_name[0] == '.') continue;
        char *from = NULL, *to = NULL;
        if (asprintf(&from, "%s/%s", source, entry->d_name) < 0 ||
            asprintf(&to, "%s/%s", destination, entry->d_name) < 0)
            cald_store_error("allocating store path");
        struct stat info;
        if (lstat(to, &info) == 0) { free(from); free(to); continue; }
        if (stat(from, &info) < 0) {
            if (errno == ENOENT) { free(from); free(to); continue; }
            cald_store_error(from);
        }
        if (S_ISDIR(info.st_mode)) {
            if (mkdir(to, 0755) < 0) cald_store_error(to);
        } else {
            int fd = open(to, O_CREAT | O_WRONLY | O_CLOEXEC, 0644);
            if (fd < 0) cald_store_error(to);
            close(fd);
        }
        if (mount(from, to, "none", MS_BIND | MS_REC, NULL) < 0)
            cald_store_error(from);
        free(from);
        free(to);
    }
    closedir(directory);
}

static void cald_bind_store_union(const char *image_store, const char *destination)
{
    if (mount("tmpfs", destination, "tmpfs", 0, "mode=0755") < 0)
        cald_store_error(destination);
    cald_bind_store_entries(image_store, destination);
    cald_bind_store_entries("/nix/store", destination);
}
