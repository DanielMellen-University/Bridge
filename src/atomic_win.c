#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "atomic_path.h"
#include "atomic_write.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

struct bridge_win_target {
    wchar_t *path;
    wchar_t *parent;
    HANDLE *guard;
    size_t count;
};

static int failed(HANDLE file) {
    return file == INVALID_HANDLE_VALUE;
}

static wchar_t *wide_utf8(const char *s) {
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *out;
    if (size <= 0) return NULL;
    out = malloc((size_t)size * sizeof *out);
    if (!out) return NULL;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, out, size)) {
        free(out);
        return NULL;
    }
    for (wchar_t *p = out; *p; ++p)
        if (*p == L'/') *p = L'\\';
    return out;
}

static wchar_t *join(const wchar_t *parent, const wchar_t *leaf) {
    size_t left = wcslen(parent), right = wcslen(leaf);
    wchar_t *path;
    if (left + right + 2 > 32767) return NULL;
    path = malloc((left + right + 2) * sizeof *path);
    if (!path) return NULL;
    memcpy(path, parent, left * sizeof *path);
    if (left && parent[left - 1] != L'\\') path[left++] = L'\\';
    memcpy(path + left, leaf, (right + 1) * sizeof *path);
    return path;
}

static HANDLE lock_directory(const wchar_t *path) {
    BY_HANDLE_FILE_INFORMATION info;
    HANDLE handle = CreateFileW(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING,
                                FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (failed(handle)) return handle;
    if (!GetFileInformationByHandle(handle, &info) ||
        !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        CloseHandle(handle);
        return INVALID_HANDLE_VALUE;
    }
    return handle;
}

static void drop_target(struct bridge_win_target *target) {
    for (size_t i = target->count; i > 0; --i) CloseHandle(target->guard[i - 1]);
    free(target->guard);
    free(target->parent);
    free(target->path);
}

static int prepare_target(const char *root, const char *relative, struct bridge_win_target *target) {
    wchar_t *wide_root = NULL, *wide_rel = NULL, *raw = NULL, *p;
    wchar_t *leaf;
    DWORD size, written;
    int result = -1;
    memset(target, 0, sizeof *target);
    if (!root[0] || !bridge_atomic_relative(relative, 1)) return -1;
    wide_root = wide_utf8(root);
    wide_rel = wide_utf8(relative);
    if (!wide_root || !wide_rel) goto done;
    raw = join(wide_root, wide_rel);
    if (!raw) goto done;
    size = GetFullPathNameW(raw, 0, NULL, NULL);
    if (size < 4 || size >= 32767) goto done;
    target->path = malloc(size * sizeof *target->path);
    if (!target->path) goto done;
    written = GetFullPathNameW(raw, size, target->path, NULL);
    if (!written || written >= size || target->path[1] != L':' ||
        target->path[2] != L'\\') goto done;  /* No UNC or device roots. */
    leaf = wcsrchr(target->path, L'\\');
    if (!leaf || !leaf[1]) goto done;
    /* Include the drive's root separator when it is the only parent. */
    size_t parent_length = (size_t)(leaf - target->path);
    if (parent_length < 3) parent_length = 3;
    target->parent = calloc(parent_length + 1, sizeof *target->parent);
    target->guard = malloc((parent_length + 1) * sizeof *target->guard);
    if (!target->parent || !target->guard) goto done;
    memcpy(target->parent, target->path, parent_length * sizeof *target->parent);
    /* Keep every ancestor opened without delete sharing until publication. */
    for (p = target->parent + 3;; ++p) {
        if (*p == L'\\' || !*p) {
            wchar_t saved = *p;
            HANDLE guard;
            *p = 0;
            guard = lock_directory(target->parent);
            *p = saved;
            if (failed(guard)) goto done;
            target->guard[target->count++] = guard;
            if (!saved) break;
        }
    }
    result = 0;
done:
    free(raw);
    free(wide_rel);
    free(wide_root);
    if (result != 0) drop_target(target);
    return result;
}

int bridge_atomic_kind(const char *root, const char *relative) {
    struct bridge_win_target target;
    DWORD attrs;
    int result = -1;
    if (prepare_target(root, relative, &target) != 0) return -1;
    attrs = GetFileAttributesW(target.path);
    if (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT))
        result = attrs & FILE_ATTRIBUTE_DIRECTORY ? 2 : 1;
    else if (attrs == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND)
        result = 0;
    drop_target(&target);
    return result;
}

int bridge_atomic_mkdir(const char *root, const char *relative) {
    struct bridge_win_target target;
    int result;
    if (prepare_target(root, relative, &target) != 0) return -1;
    result = CreateDirectoryW(target.path, NULL) ? 0 : -1;
    drop_target(&target);
    return result;
}

static int ordinary(HANDLE object, BY_HANDLE_FILE_INFORMATION *info) {
    return GetFileInformationByHandle(object, info) && GetFileType(object) == FILE_TYPE_DISK &&
           info->nNumberOfLinks == 1 &&
           !(info->dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT |
                                       FILE_ATTRIBUTE_ENCRYPTED | FILE_ATTRIBUTE_READONLY));
}

static int same_object(const BY_HANDLE_FILE_INFORMATION *a, const BY_HANDLE_FILE_INFORMATION *b) {
    return a->dwVolumeSerialNumber == b->dwVolumeSerialNumber &&
           a->nFileIndexHigh == b->nFileIndexHigh && a->nFileIndexLow == b->nFileIndexLow &&
           a->nFileSizeHigh == b->nFileSizeHigh && a->nFileSizeLow == b->nFileSizeLow &&
           a->dwFileAttributes == b->dwFileAttributes &&
           CompareFileTime(&a->ftLastWriteTime, &b->ftLastWriteTime) == 0;
}

static PSECURITY_DESCRIPTOR security(HANDLE handle) {
    DWORD needed = 0;
    SECURITY_INFORMATION flags = OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
    PSECURITY_DESCRIPTOR descriptor;
    (void)GetKernelObjectSecurity(handle, flags, NULL, 0, &needed);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || !needed || needed > 65536) return NULL;
    descriptor = malloc(needed);
    if (!descriptor) return NULL;
    if (!GetKernelObjectSecurity(handle, flags, descriptor, needed, &needed)) {
        free(descriptor);
        return NULL;
    }
    return descriptor;
}

static int same_sid(PSID a, PSID b) {
    return a && b ? EqualSid(a, b) : a == b;
}

static int same_security(HANDLE original, HANDLE staged) {
    PSECURITY_DESCRIPTOR a = security(original), b = security(staged);
    PSID owner_a, owner_b, group_a, group_b;
    PACL acl_a, acl_b;
    SECURITY_DESCRIPTOR_CONTROL control_a, control_b;
    DWORD revision_a, revision_b;
    BOOL present_a, present_b, ignored;
    int okay = 0;
    if (!a || !b ||
        !GetSecurityDescriptorOwner(a, &owner_a, &ignored) ||
        !GetSecurityDescriptorOwner(b, &owner_b, &ignored) ||
        !GetSecurityDescriptorGroup(a, &group_a, &ignored) ||
        !GetSecurityDescriptorGroup(b, &group_b, &ignored) ||
        !GetSecurityDescriptorDacl(a, &present_a, &acl_a, &ignored) ||
        !GetSecurityDescriptorDacl(b, &present_b, &acl_b, &ignored) ||
        !GetSecurityDescriptorControl(a, &control_a, &revision_a) ||
        !GetSecurityDescriptorControl(b, &control_b, &revision_b)) goto done;
    okay = same_sid(owner_a, owner_b) && same_sid(group_a, group_b) && present_a == present_b &&
           ((control_a ^ control_b) & SE_DACL_PROTECTED) == 0 &&
           (acl_a && acl_b ? acl_a->AclSize == acl_b->AclSize &&
                            memcmp(acl_a, acl_b, acl_a->AclSize) == 0 : acl_a == acl_b);
done:
    free(a);
    free(b);
    return okay;
}

static wchar_t *create_stage(const wchar_t *parent) {
    static uint64_t counter;
    const uint64_t seed = ((uint64_t)GetCurrentProcessId() << 32) ^ GetTickCount64() ^ ++counter;
    for (unsigned i = 0; i < 64; ++i) {
        char name[BRIDGE_STAGE_CAP];
        wchar_t wide[BRIDGE_STAGE_CAP];
        wchar_t *path;
        bridge_stage_name(name, seed + i);
        for (size_t j = 0; j < BRIDGE_STAGE_CAP; ++j) wide[j] = (unsigned char)name[j];
        path = join(parent, wide);
        if (!path) return NULL;
        if (CreateDirectoryW(path, NULL)) return path;
        DWORD reason = GetLastError();
        free(path);
        if (reason != ERROR_ALREADY_EXISTS && reason != ERROR_FILE_EXISTS) return NULL;
    }
    return NULL;
}

static void checkpoint(const struct bridge_write_options *opts, const char *phase) {
    if (opts->checkpoint) opts->checkpoint(phase, opts->cookie);
}

static int publish(HANDLE file, const wchar_t *path, int fresh) {
    size_t length = wcslen(path) * sizeof *path;
    size_t n = sizeof(FILE_RENAME_INFO) + length;
    FILE_RENAME_INFO *info = calloc(1, n);
    int okay;
    if (!info) return 0;
    info->ReplaceIfExists = fresh ? FALSE : TRUE;
    info->RootDirectory = NULL;
    info->FileNameLength = (DWORD)length;
    memcpy(info->FileName, path, length);
    okay = SetFileInformationByHandle(file, FileRenameInfo, info, (DWORD)n);
    free(info);
    return okay;
}

int bridge_atomic_write(const char *root, const char *relative, const char *bytes,
                        size_t length, const struct bridge_write_options *opts) {
    struct bridge_win_target target;
    HANDLE old = INVALID_HANDLE_VALUE, file = INVALID_HANDLE_VALUE, dir = INVALID_HANDLE_VALUE;
    BY_HANDLE_FILE_INFORMATION prior, current;
    wchar_t *stage = NULL, *payload = NULL;
    int result = -1;
    size_t at = 0;
    if (opts->mode != -1 || prepare_target(root, relative, &target) != 0) return -1;
    if (!opts->fresh) {
        old = CreateFileW(target.path, GENERIC_WRITE | FILE_READ_ATTRIBUTES | READ_CONTROL,
                          FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                          FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (failed(old) || !ordinary(old, &prior)) goto done;
    } else {
        DWORD attrs = GetFileAttributesW(target.path), reason = GetLastError();
        if (attrs != INVALID_FILE_ATTRIBUTES || reason != ERROR_FILE_NOT_FOUND) goto done;
    }
    stage = create_stage(target.parent);
    if (!stage) goto done;
    dir = lock_directory(stage);
    if (failed(dir)) goto done;
    checkpoint(opts, "staged");
    payload = join(stage, L"payload");
    if (!payload) goto done;
    file = CreateFileW(payload, GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES | READ_CONTROL,
                       FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (failed(file) || !ordinary(file, &current) || (!opts->fresh && !same_security(old, file))) goto done;
    while (at < length) {
        const DWORD size = (DWORD)(length - at > 65536 ? 65536 : length - at);
        DWORD actual = 0;
        if (!WriteFile(file, bytes + at, size, &actual, NULL) || !actual) goto done;
        at += actual;
        checkpoint(opts, "writing");
    }
    if (!FlushFileBuffers(file) || !ordinary(file, &current) ||
        (((uint64_t)current.nFileSizeHigh << 32) | current.nFileSizeLow) != length) goto done;
    checkpoint(opts, "before-rename");
    if (!opts->fresh) {
        HANDLE latest = CreateFileW(target.path, FILE_READ_ATTRIBUTES,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        int unchanged = !failed(latest) && ordinary(latest, &current) && same_object(&prior, &current);
        if (!failed(latest)) CloseHandle(latest);
        if (!unchanged) goto done;
        CloseHandle(old);
        old = INVALID_HANDLE_VALUE;
    }
    if (!publish(file, target.path, opts->fresh)) goto done;
    result = 0;
    checkpoint(opts, "after-rename");
done:
    if (!failed(file)) CloseHandle(file);
    if (!failed(old)) CloseHandle(old);
    if (result != 0 && payload && !failed(dir)) (void)DeleteFileW(payload);
    if (!failed(dir)) CloseHandle(dir);
    if (stage) (void)RemoveDirectoryW(stage);
    free(payload);
    free(stage);
    drop_target(&target);
    return result;
}
