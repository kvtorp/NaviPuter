#include "ram_files.h"
#include <logging.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>

static bool outOfMemory = false;
static bool refusing = false;

bool ram_files_out_of_memory() {
    return outOfMemory;
}

void ram_files_refuse(const bool refused) {
    refusing = refused;
}

#ifdef ESP_PLATFORM

#include <esp_vfs.h>
#include <esp_heap_caps.h>

/*
 * A few files, each a table of blocks taken from the heap as it is written: a block is never moved, so a file grows
 * without needing more memory than it holds. A hole left by writing past the end reads as zeros
 */
static constexpr int RAM_FILE_COUNT = 4;
static constexpr int RAM_DESCRIPTOR_COUNT = 4;
static constexpr size_t RAM_NAME_LENGTH = 32;
static constexpr size_t RAM_BLOCK = 4096;
static constexpr size_t RAM_MOST_BLOCKS = 128;     // 512 KB a file, more than the heap holds

typedef struct ram_file_t {
    bool used;
    char name[RAM_NAME_LENGTH];
    uint8_t *blocks[RAM_MOST_BLOCKS];
    size_t size;
} ram_file_t;

typedef struct ram_descriptor_t {
    int file;               // -1 when the descriptor is free
    size_t position;
    bool append;
} ram_descriptor_t;

static ram_file_t files[RAM_FILE_COUNT] = {};
static ram_descriptor_t descriptors[RAM_DESCRIPTOR_COUNT] = {};
static bool mounted = false;

static void empty(ram_file_t &file) {
    for (uint8_t *&block : file.blocks) {
        free(block);
        block = nullptr;
    }

    file.size = 0;
}

// The file of a path as the VFS gives it, below the folder: "/body.idx"; -1 if there is none
static int find(const char *path) {
    int found = -1;

    for (int n = 0; n < RAM_FILE_COUNT; n++) {
        found = files[n].used && strcmp(files[n].name, path) == 0 ? n : found;
    }

    return found;
}

static ram_descriptor_t *descriptor(const int fd) {
    const bool valid = fd >= 0 && fd < RAM_DESCRIPTOR_COUNT && descriptors[fd].file >= 0;
    return valid ? &descriptors[fd] : nullptr;
}

static int make(const char *path) {
    for (int n = 0; n < RAM_FILE_COUNT; n++) {
        if (files[n].used) {
            continue;
        }

        files[n] = {};
        files[n].used = true;
        strncpy(files[n].name, path, RAM_NAME_LENGTH - 1);
        return n;
    }

    return -1;
}

static int ram_open(const char *path, const int flags, int) {
    int file = find(path);
    const bool create = (flags & O_CREAT) != 0;

    if (file >= 0 && create && (flags & O_EXCL) != 0) {
        errno = EEXIST;
        return -1;
    }

    if (file < 0 && !create) {
        errno = ENOENT;
        return -1;
    }

    file = file >= 0 ? file : (strlen(path) < RAM_NAME_LENGTH ? make(path) : -1);

    if (file < 0) {
        errno = ENOSPC;
        return -1;
    }

    if ((flags & O_TRUNC) != 0) {
        empty(files[file]);
    }

    for (int fd = 0; fd < RAM_DESCRIPTOR_COUNT; fd++) {
        if (descriptors[fd].file < 0) {
            descriptors[fd] = { file, 0, (flags & O_APPEND) != 0 };
            return fd;
        }
    }

    errno = ENFILE;
    return -1;
}

static ssize_t ram_read(const int fd, void *destination, const size_t size) {
    ram_descriptor_t *d = descriptor(fd);

    if (d == nullptr) {
        errno = EBADF;
        return -1;
    }

    const ram_file_t &file = files[d->file];
    const size_t available = d->position < file.size ? file.size - d->position : 0;
    const size_t total = size < available ? size : available;
    uint8_t *to = (uint8_t *) destination;
    size_t done = 0;

    while (done < total) {
        const size_t block = (d->position + done) / RAM_BLOCK;
        const size_t offset = (d->position + done) % RAM_BLOCK;
        const size_t piece = total - done < RAM_BLOCK - offset ? total - done : RAM_BLOCK - offset;
        const uint8_t *from = file.blocks[block];

        if (from == nullptr) {
            memset(to + done, 0, piece);
        } else {
            memcpy(to + done, from + offset, piece);
        }

        done += piece;
    }

    d->position += total;
    return (ssize_t) total;
}

static ssize_t ram_write(const int fd, const void *source, const size_t size) {
    ram_descriptor_t *d = descriptor(fd);

    if (d == nullptr) {
        errno = EBADF;
        return -1;
    }

    ram_file_t &file = files[d->file];
    const uint8_t *from = (const uint8_t *) source;
    size_t done = 0;

    if (d->append) {
        d->position = file.size;
    }

    while (done < size) {
        const size_t block = (d->position + done) / RAM_BLOCK;
        const size_t offset = (d->position + done) % RAM_BLOCK;
        const size_t piece = size - done < RAM_BLOCK - offset ? size - done : RAM_BLOCK - offset;

        if (block < RAM_MOST_BLOCKS && file.blocks[block] == nullptr) {
            file.blocks[block] = (uint8_t *) calloc(1, RAM_BLOCK);
        }

        if (block >= RAM_MOST_BLOCKS || file.blocks[block] == nullptr) {
            outOfMemory = true;
            errno = ENOSPC;
            return -1;
        }

        memcpy(file.blocks[block] + offset, from + done, piece);
        done += piece;
    }

    d->position += size;
    file.size = d->position > file.size ? d->position : file.size;
    return (ssize_t) size;
}

static off_t ram_lseek(const int fd, const off_t offset, const int mode) {
    ram_descriptor_t *d = descriptor(fd);

    if (d == nullptr) {
        errno = EBADF;
        return -1;
    }

    const off_t base = mode == SEEK_SET ? 0 : mode == SEEK_CUR ? (off_t) d->position : (off_t) files[d->file].size;
    const off_t position = base + offset;

    if (position < 0 || (mode != SEEK_SET && mode != SEEK_CUR && mode != SEEK_END)) {
        errno = EINVAL;
        return -1;
    }

    d->position = (size_t) position;
    return position;
}

static int ram_close(const int fd) {
    ram_descriptor_t *d = descriptor(fd);

    if (d == nullptr) {
        errno = EBADF;
        return -1;
    }

    d->file = -1;
    return 0;
}

static int ram_fstat(const int fd, struct stat *status) {
    ram_descriptor_t *d = descriptor(fd);

    if (d == nullptr) {
        errno = EBADF;
        return -1;
    }

    memset(status, 0, sizeof(*status));
    status->st_mode = S_IFREG | 0666;
    status->st_size = (off_t) files[d->file].size;
    return 0;
}

static int ram_stat(const char *path, struct stat *status) {
    const int file = find(path);

    if (file < 0) {
        errno = ENOENT;
        return -1;
    }

    memset(status, 0, sizeof(*status));
    status->st_mode = S_IFREG | 0666;
    status->st_size = (off_t) files[file].size;
    return 0;
}

static int ram_unlink(const char *path) {
    const int file = find(path);

    if (file < 0) {
        errno = ENOENT;
        return -1;
    }

    empty(files[file]);
    files[file].used = false;
    return 0;
}

// Nothing to sync: memory is written as it is changed
static int ram_fsync(int) {
    return 0;
}

bool ram_files_begin() {
    outOfMemory = false;

    if (refusing) {
        return false;
    }

    if (mounted) {
        return true;
    }

    for (ram_descriptor_t &d : descriptors) {
        d.file = -1;
    }

    esp_vfs_t vfs;
    memset(&vfs, 0, sizeof(vfs));
    vfs.flags = ESP_VFS_FLAG_DEFAULT;
    vfs.open = ram_open;
    vfs.read = ram_read;
    vfs.write = ram_write;
    vfs.lseek = ram_lseek;
    vfs.close = ram_close;
    vfs.fstat = ram_fstat;
    vfs.stat = ram_stat;
    vfs.unlink = ram_unlink;
    vfs.fsync = ram_fsync;

    const esp_err_t registered = esp_vfs_register(RAM_FOLDER, &vfs, nullptr);

    if (registered != ESP_OK) {
        LOG_ERROR("ER0143", "Files in memory could not be mounted at %s, error %d", RAM_FOLDER, (int) registered);
        return false;
    }

    mounted = true;
    return true;
}

bool ram_files_end() {
    size_t blocks = 0;

    for (ram_descriptor_t &d : descriptors) {
        d.file = -1;
    }

    for (ram_file_t &file : files) {
        for (const uint8_t *block : file.blocks) {
            blocks += block != nullptr ? 1 : 0;
        }

        empty(file);
        file.used = false;
    }

    LOG_STATUS("Files in memory: %u KB given back, the heap %u bytes free", (unsigned) (blocks * RAM_BLOCK / 1024),
               (unsigned) heap_caps_get_free_size(MALLOC_CAP_8BIT));
    return !outOfMemory;
}

#else

// On the PC, a folder of the card's copy (pc_path, tools/pc_selftest/Arduino.h): the same files, on disk
bool ram_files_begin() {
    outOfMemory = false;

    if (refusing) {
        return false;
    }

    mkdir(RAM_FOLDER, 0777);

    return true;
}

bool ram_files_end() {
    return !outOfMemory;
}

#endif
