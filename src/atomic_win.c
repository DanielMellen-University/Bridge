#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <aclapi.h>
#include <winternl.h>
#include "atomic_path.h"
#include "atomic_write.h"
#include "log_local.h"
#include "conflict_vault.h"
#include "trash_native.h"
#include "undo_native.h"
#include "trash_recovery.h"
#include "two_way_native.h"
#include <stdio.h>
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

static int same_directory(const BY_HANDLE_FILE_INFORMATION *a, const BY_HANDLE_FILE_INFORMATION *b) {
    return a->dwVolumeSerialNumber == b->dwVolumeSerialNumber &&
           a->nFileIndexHigh == b->nFileIndexHigh && a->nFileIndexLow == b->nFileIndexLow;
}

static int includes_directory(const struct bridge_win_target *dir, const BY_HANDLE_FILE_INFORMATION *needle) {
    for (size_t i = 0; i < dir->count; ++i) {
        BY_HANDLE_FILE_INFORMATION here;
        if (!GetFileInformationByHandle(dir->guard[i], &here)) return -1;
        if (same_directory(&here, needle)) return 1;
    }
    /* prepare_target guards each named ancestor. A drive root has no
     * component of its own and must also participate in overlap checks. */
    wchar_t drive[] = {dir->path[0], L':', L'\\', L'\0'};
    HANDLE top = lock_directory(drive);
    BY_HANDLE_FILE_INFORMATION info;
    if (failed(top)) return -1;
    int result = GetFileInformationByHandle(top, &info) ? same_directory(&info, needle) : -1;
    CloseHandle(top);
    return result;
}

int bridge_tw_pair(const char *left, const char *right, struct bridge_root_pair *out) {
    struct bridge_win_target l, r;
    BY_HANDLE_FILE_INFORMATION a, b;
    int result = -1;
    if (prepare_target(left, ".bridge-root-probe", &l) != 0) return -1;
    if (prepare_target(right, ".bridge-root-probe", &r) != 0) {
        drop_target(&l);
        return -1;
    }
    if (l.count && r.count &&
        GetFileInformationByHandle(l.guard[l.count - 1], &a) &&
        GetFileInformationByHandle(r.guard[r.count - 1], &b) &&
        includes_directory(&l, &b) == 0 && includes_directory(&r, &a) == 0) {
        int ln = snprintf(out->left, sizeof out->left, "%lx:%lx:%lx", (unsigned long)a.dwVolumeSerialNumber,
                          (unsigned long)a.nFileIndexHigh, (unsigned long)a.nFileIndexLow);
        int rn = snprintf(out->right, sizeof out->right, "%lx:%lx:%lx", (unsigned long)b.dwVolumeSerialNumber,
                          (unsigned long)b.nFileIndexHigh, (unsigned long)b.nFileIndexLow);
        if (ln > 0 && (size_t)ln < sizeof out->left && rn > 0 && (size_t)rn < sizeof out->right)
            result = 0;
    }
    drop_target(&l);
    drop_target(&r);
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
           !(info->dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
}

static HANDLE hold_recovery_file(const struct bridge_win_target *target) {
    BY_HANDLE_FILE_INFORMATION info;
    /* Holding read-only share access prevents other write/delete opens
     * for this exact object while the original is marked for deletion. */
    HANDLE file = CreateFileW(target->path, GENERIC_READ | FILE_READ_ATTRIBUTES | READ_CONTROL,
                              FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (!failed(file) && !ordinary(file, &info)) {
        CloseHandle(file);
        return INVALID_HANDLE_VALUE;
    }
    return file;
}

int bridge_trash_hold_windows(const char *root, const char *receipt, const char *payload,
                             bridge_trash_locked_action action, void *cookie) {
    struct bridge_win_target note_target, bytes_target;
    int result = BRIDGE_WRITE_ARCHIVE, bytes_ready = 0;
    HANDLE data = INVALID_HANDLE_VALUE;
    if (prepare_target(root, receipt, &note_target) != 0) return result;
    HANDLE note = hold_recovery_file(&note_target);
    if (failed(note)) goto done;
    if (payload) {
        if (prepare_target(root, payload, &bytes_target) != 0) goto done;
        bytes_ready = 1;
        data = hold_recovery_file(&bytes_target);
        if (failed(data)) goto done;
    }
    result = action(cookie);
done:
    if (!failed(data)) CloseHandle(data);
    if (bytes_ready) drop_target(&bytes_target);
    if (!failed(note)) CloseHandle(note);
    drop_target(&note_target);
    return result;
}

static int same_object(const BY_HANDLE_FILE_INFORMATION *a, const BY_HANDLE_FILE_INFORMATION *b) {
    return a->dwVolumeSerialNumber == b->dwVolumeSerialNumber &&
           a->nFileIndexHigh == b->nFileIndexHigh && a->nFileIndexLow == b->nFileIndexLow &&
           a->nFileSizeHigh == b->nFileSizeHigh && a->nFileSizeLow == b->nFileSizeLow &&
           a->dwFileAttributes == b->dwFileAttributes &&
           CompareFileTime(&a->ftLastWriteTime, &b->ftLastWriteTime) == 0;
}

int bridge_undo_identity(const char *root, const char *relative, int folder, char out[BRIDGE_UNDO_ID_CAP]) {
    struct bridge_win_target target;
    BY_HANDLE_FILE_INFORMATION info;
    int result = -1;
    if (prepare_target(root, relative, &target) != 0) return -1;
    const DWORD flags = FILE_FLAG_OPEN_REPARSE_POINT | (folder ? FILE_FLAG_BACKUP_SEMANTICS : 0);
    HANDLE file = CreateFileW(target.path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ,
                              NULL, OPEN_EXISTING, flags, NULL);
    if (failed(file) || !GetFileInformationByHandle(file, &info) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        (folder ? !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) : !ordinary(file, &info))) goto done;
    int n = snprintf(out, BRIDGE_UNDO_ID_CAP, "%lx:%lx:%lx", (unsigned long)info.dwVolumeSerialNumber,
                     (unsigned long)info.nFileIndexHigh, (unsigned long)info.nFileIndexLow);
    if (!folder && n > 0 && n < BRIDGE_UNDO_ID_CAP) {
        FILE_BASIC_INFO basic;
        if (!GetFileInformationByHandleEx(file, FileBasicInfo, &basic, sizeof basic)) goto done;
        const int suffix = snprintf(out + n, BRIDGE_UNDO_ID_CAP - (size_t)n, ":%llx",
                                    (unsigned long long)basic.ChangeTime.QuadPart);
        if (suffix <= 0 || suffix >= BRIDGE_UNDO_ID_CAP - n) goto done;
    }
    if (n > 0 && n < BRIDGE_UNDO_ID_CAP) result = 0;
done:
    if (!failed(file)) CloseHandle(file);
    drop_target(&target);
    return result;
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

static int same_acl(const ACL *a, const ACL *b) {
    if (!a || !b) return a == b;
    if (a->AceCount != b->AceCount) return 0;
    for (DWORD i = 0; i < a->AceCount; ++i) {
        ACE_HEADER *first, *second;
        if (!GetAce((PACL)a, i, (void **)&first) || !GetAce((PACL)b, i, (void **)&second) ||
            first->AceSize != second->AceSize || memcmp(first, second, first->AceSize) != 0) return 0;
    }
    return 1;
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
           ((control_a ^ control_b) & SE_DACL_PROTECTED) == 0 && same_acl(acl_a, acl_b);
done:
    free(a);
    free(b);
    return okay;
}

static int apply_final_security(HANDLE expected, HANDLE staged) {
    PSECURITY_DESCRIPTOR descriptor = security(expected);
    SECURITY_DESCRIPTOR_CONTROL control;
    DWORD revision;
    PACL desired;
    SECURITY_INFORMATION flags = DACL_SECURITY_INFORMATION;
    BOOL present, ignored;
    int okay = 0;
    if (!descriptor || !GetSecurityDescriptorDacl(descriptor, &present, &desired, &ignored) ||
        !present || !desired || !GetSecurityDescriptorControl(descriptor, &control, &revision)) goto done;
    if (control & SE_DACL_PROTECTED) flags |= PROTECTED_DACL_SECURITY_INFORMATION;
    else flags |= UNPROTECTED_DACL_SECURITY_INFORMATION;
    /* Apply the complete selected ACL, including its inherited ACEs. The
     * handle-only operation must not assume the kernel will re-inherit every
     * ACE when a protected private stage is made unprotected again. */
    if (SetKernelObjectSecurity(staged, flags, descriptor) && same_security(expected, staged)) {
        okay = 1;
    } else if (SetSecurityInfo(staged, SE_FILE_OBJECT, flags, NULL, NULL, desired, NULL) == ERROR_SUCCESS) {
        okay = same_security(expected, staged);
    }
done:
    free(descriptor);
    return okay;
}

struct owner_only {
    SECURITY_DESCRIPTOR descriptor;
    SECURITY_ATTRIBUTES attributes;
    TOKEN_USER *user;
    ACL *acl;
};

static int private_policy(struct owner_only *policy, DWORD inheritance, int set_owner) {
    HANDLE token;
    DWORD size = 0, acl_size;
    PSID sid;
    memset(policy, 0, sizeof *policy);
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return 0;
    (void)GetTokenInformation(token, TokenUser, NULL, 0, &size);
    if (!size || size > 65536 || !(policy->user = malloc(size)) ||
        !GetTokenInformation(token, TokenUser, policy->user, size, &size)) {
        CloseHandle(token);
        return 0;
    }
    CloseHandle(token);
    sid = policy->user->User.Sid;
    if (!IsValidSid(sid)) return 0;
    acl_size = sizeof(ACL) + offsetof(ACCESS_ALLOWED_ACE, SidStart) + GetLengthSid(sid);
    policy->acl = malloc(acl_size);
    if (!policy->acl || !InitializeAcl(policy->acl, acl_size, ACL_REVISION) ||
        !AddAccessAllowedAceEx(policy->acl, ACL_REVISION, inheritance, FILE_ALL_ACCESS, sid) ||
        !InitializeSecurityDescriptor(&policy->descriptor, SECURITY_DESCRIPTOR_REVISION) ||
        (set_owner && !SetSecurityDescriptorOwner(&policy->descriptor, sid, FALSE)) ||
        !SetSecurityDescriptorDacl(&policy->descriptor, TRUE, policy->acl, FALSE) ||
        !SetSecurityDescriptorControl(&policy->descriptor, SE_DACL_PROTECTED, SE_DACL_PROTECTED))
        return 0;
    policy->attributes.nLength = sizeof policy->attributes;
    policy->attributes.lpSecurityDescriptor = &policy->descriptor;
    policy->attributes.bInheritHandle = FALSE;
    return 1;
}

static int owner_only_policy(PSECURITY_DESCRIPTOR descriptor, PSID user, int require_protection,
                             int directory, int require_owner) {
    SECURITY_DESCRIPTOR_CONTROL control;
    DWORD revision;
    PACL acl;
    ACCESS_ALLOWED_ACE *ace;
    PSID owner;
    BOOL present, ignored;
    if (!descriptor || !user ||
        (require_owner && (!GetSecurityDescriptorOwner(descriptor, &owner, &ignored) ||
                           !owner || !EqualSid(owner, user)))) return 0;
    return GetSecurityDescriptorControl(descriptor, &control, &revision) &&
        (!require_protection || (control & SE_DACL_PROTECTED)) &&
        GetSecurityDescriptorDacl(descriptor, &present, &acl, &ignored) && present && acl &&
        acl->AceCount == 1 && GetAce(acl, 0, (void **)&ace) &&
        ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && EqualSid(&ace->SidStart, user) &&
        !(ace->Header.AceFlags & INHERIT_ONLY_ACE) &&
        (!directory || (ace->Header.AceFlags & (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)) ==
                       (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE));
}

static int owner_only_handle(HANDLE handle, PSID user, int require_protection, int directory, int require_owner) {
    PSECURITY_DESCRIPTOR descriptor = security(handle);
    int okay = owner_only_policy(descriptor, user, require_protection, directory, require_owner);
    free(descriptor);
    return okay;
}

int bridge_tw_list(const char *root, const char *relative, bridge_tw_name visit, void *context) {
    struct bridge_win_target target;
    WIN32_FIND_DATAW entry;
    static const char probe[] = ".bridge-root-probe";
    size_t n = strlen(relative);
    char *path = NULL;
    wchar_t *glob;
    HANDLE scan;
    int result = -1;
    if (n > 4096 || (n && !bridge_atomic_relative(relative, 1))) return -1;
    path = malloc(n + sizeof probe + 1);
    if (!path) return -1;
    if (n) {
        memcpy(path, relative, n);
        path[n++] = '/';
    }
    memcpy(path + n, probe, sizeof probe);
    int ready = prepare_target(root, path, &target);
    free(path);
    if (ready != 0) return -1;
    glob = join(target.parent, L"*");
    if (!glob) {
        drop_target(&target);
        return -1;
    }
    scan = FindFirstFileW(glob, &entry);
    const DWORD reason = GetLastError();
    free(glob);
    if (failed(scan)) {
        result = reason == ERROR_FILE_NOT_FOUND ? 0 : -1;
    } else {
        for (size_t i = 0; i < 131072; ++i) {
            if (wcscmp(entry.cFileName, L".") && wcscmp(entry.cFileName, L"..")) {
                char utf8[1024];
                if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, entry.cFileName, -1,
                                        utf8, sizeof utf8, NULL, NULL) || visit(utf8, context) != 0)
                    break;
            }
            if (!FindNextFileW(scan, &entry)) {
                result = GetLastError() == ERROR_NO_MORE_FILES ? 0 : -1;
                break;
            }
        }
        if (!FindClose(scan)) result = -1;
    }
    drop_target(&target);
    return result;
}

int bridge_tw_read(const char *root, const char *relative, int private_file,
                   char **out, size_t *size) {
    struct bridge_win_target target;
    HANDLE file;
    BY_HANDLE_FILE_INFORMATION before, after;
    struct owner_only policy = {0};
    char *buffer = NULL;
    int result = -1;
    if (prepare_target(root, relative, &target) != 0) return -1;
    file = CreateFileW(target.path, GENERIC_READ | FILE_READ_ATTRIBUTES | READ_CONTROL,
                       FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (failed(file) || !ordinary(file, &before) ||
        (private_file && (!private_policy(&policy, 0, 0) ||
             !owner_only_handle(file, policy.user->User.Sid, 0, 0, 1)))) goto done;
    const uint64_t length = ((uint64_t)before.nFileSizeHigh << 32) | before.nFileSizeLow;
    if (length > BRIDGE_TW_FILE_LIMIT || !(buffer = malloc(length ? (size_t)length : 1))) goto done;
    for (size_t at = 0; at < length;) {
        DWORD n, want = (DWORD)(length - at > 65536 ? 65536 : length - at);
        if (!ReadFile(file, buffer + at, want, &n, NULL) || !n) goto done;
        at += n;
    }
    if (!ordinary(file, &after) || !same_object(&before, &after)) goto done;
    *out = buffer;
    *size = (size_t)length;
    buffer = NULL;
    result = 0;
done:
    free(buffer);
    free(policy.acl);
    free(policy.user);
    if (!failed(file)) CloseHandle(file);
    drop_target(&target);
    return result;
}

#if defined(BRIDGE_TEST_LOG_OWNER_CHECK)
/* Synthetic ACL descriptor fixture; never present in the shipped CLI. */
int bridge_test_log_owner_policy(PSECURITY_DESCRIPTOR descriptor, PSID user) {
    return owner_only_policy(descriptor, user, 1, 0, 1);
}
#endif

static HANDLE create_sibling(const wchar_t *parent, DWORD access, SECURITY_ATTRIBUTES *policy) {
    static uint64_t counter;
    const uint64_t seed = ((uint64_t)GetCurrentProcessId() << 32) ^ GetTickCount64() ^ ++counter;
    for (unsigned i = 0; i < 64; ++i) {
        char name[BRIDGE_STAGE_CAP];
        wchar_t wide[BRIDGE_STAGE_CAP];
        wchar_t *path;
        HANDLE file;
        DWORD reason;
        bridge_stage_name(name, seed + i);
        for (size_t j = 0; j < BRIDGE_STAGE_CAP; ++j) wide[j] = (unsigned char)name[j];
        path = join(parent, wide);
        if (!path) return INVALID_HANDLE_VALUE;
        file = CreateFileW(path, access, FILE_SHARE_READ | FILE_SHARE_DELETE, policy, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        reason = GetLastError();
        free(path);
        if (!failed(file)) return file;
        if (reason != ERROR_ALREADY_EXISTS && reason != ERROR_FILE_EXISTS) break;
    }
    return INVALID_HANDLE_VALUE;
}

static void remove_sibling(HANDLE file) {
    FILE_DISPOSITION_INFO disposition;
    if (failed(file)) return;
    disposition.DeleteFile = TRUE;
    (void)SetFileInformationByHandle(file, FileDispositionInfo, &disposition, sizeof disposition);
    (void)CloseHandle(file);
}

static int ordinary_stored_metadata(HANDLE file, DWORD attrs) {
    /* FileEaInformation is the documented handle query for the EA size.
     * This requests no extra privileges and does not read any EA contents. */
    typedef NTSTATUS (NTAPI *query_information)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, FILE_INFORMATION_CLASS);
    HMODULE kernel = GetModuleHandleW(L"ntdll.dll");
    query_information query = kernel ? (query_information)GetProcAddress(kernel, "NtQueryInformationFile") : NULL;
    IO_STATUS_BLOCK status;
    ULONG ea_size = 0;
    union { FILE_STREAM_INFO stream; unsigned char data[4096]; } buffer;
    const FILE_STREAM_INFO *stream = &buffer.stream;
    const DWORD supported = FILE_ATTRIBUTE_NORMAL | FILE_ATTRIBUTE_ARCHIVE;
    if ((attrs & ~supported) || !query ||
        query(file, &status, &ea_size, sizeof ea_size, (FILE_INFORMATION_CLASS)7 /* FileEaInformation */) < 0 ||
        ea_size != 0) return 0;
    /* Unknown file attributes or attached data streams must not vanish. */
    if (!GetFileInformationByHandleEx(file, FileStreamInfo, buffer.data, sizeof buffer))
        return GetLastError() == ERROR_HANDLE_EOF;
    return stream->NextEntryOffset == 0 && stream->StreamNameLength == sizeof(L"::$DATA") - sizeof(wchar_t) &&
           memcmp(stream->StreamName, L"::$DATA", stream->StreamNameLength) == 0;
}

static int matches_bytes(HANDLE file, const BY_HANDLE_FILE_INFORMATION *info,
                         const char *expected, size_t length) {
    const uint64_t bytes = ((uint64_t)info->nFileSizeHigh << 32) | info->nFileSizeLow;
    LARGE_INTEGER start = {0};
    if (bytes != length || !SetFilePointerEx(file, start, NULL, FILE_BEGIN)) return 0;
    unsigned char scratch[16384];
    for (size_t at = 0; at < length;) {
        const DWORD want = (DWORD)(length - at > sizeof scratch ? sizeof scratch : length - at);
        DWORD count;
        if (!ReadFile(file, scratch, want, &count, NULL) || !count ||
            memcmp(scratch, expected + at, count) != 0) return 0;
        at += count;
    }
    return 1;
}

int bridge_tw_remove(const char *root, const char *relative, const char *expected, size_t length) {
    return bridge_tw_remove_checked(root, relative, expected, length, NULL, NULL);
}

int bridge_tw_remove_checked(const char *root, const char *relative, const char *expected, size_t length,
                             bridge_remove_guard guard, void *cookie) {
    struct bridge_win_target target;
    HANDLE object;
    BY_HANDLE_FILE_INFORMATION info;
    int result = BRIDGE_WRITE_ERROR;
    const int folder = expected == NULL;
    const DWORD flags = FILE_FLAG_OPEN_REPARSE_POINT | (folder ? FILE_FLAG_BACKUP_SEMANTICS : 0);
    if (prepare_target(root, relative, &target) != 0) return result;
    /* The ordinary object must grant DELETE through its native ACL.
     * Its owner can legitimately be an administrator group; only the
     * separate private baseline and log require the token user's SID.
     * No writers or competing rename/delete handles are shared. */
    object = CreateFileW(target.path, GENERIC_READ | DELETE | READ_CONTROL | FILE_READ_ATTRIBUTES,
                         FILE_SHARE_READ, NULL, OPEN_EXISTING, flags, NULL);
    if (failed(object) || !GetFileInformationByHandle(object, &info) ||
        GetFileType(object) != FILE_TYPE_DISK || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        (folder ? !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) : !ordinary(object, &info))) goto done;
    if (!folder && !matches_bytes(object, &info, expected, length)) {
        result = BRIDGE_WRITE_CHANGED;
        goto done;
    }
    if (!ordinary_stored_metadata(object, info.dwFileAttributes & ~FILE_ATTRIBUTE_DIRECTORY)) goto done;
    if (guard && !guard(cookie)) {
        result = BRIDGE_WRITE_ARCHIVE;
        goto done;
    }
    FILE_DISPOSITION_INFO disposition;
    disposition.DeleteFile = TRUE;
    if (SetFileInformationByHandle(object, FileDispositionInfo, &disposition, sizeof disposition))
        result = BRIDGE_WRITE_OK;
done:
    if (!failed(object) && !CloseHandle(object) && result == BRIDGE_WRITE_OK)
        result = BRIDGE_WRITE_DURABILITY_UNKNOWN;
    drop_target(&target);
    return result;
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
    HANDLE old = INVALID_HANDLE_VALUE, file = INVALID_HANDLE_VALUE, reference = INVALID_HANDLE_VALUE;
    BY_HANDLE_FILE_INFORMATION prior, current;
    struct owner_only policy = {0};
    int result = BRIDGE_WRITE_ERROR;
    size_t at = 0;
    if (opts->owner_private && !opts->fresh && !opts->expected) return BRIDGE_WRITE_METADATA;
    const int conflict = opts->owner_private == BRIDGE_CONFLICT_PRIVATE_WRITE;
    const int trash = opts->owner_private == BRIDGE_TRASH_PRIVATE_WRITE;
    const int undo = opts->owner_private == BRIDGE_UNDO_PRIVATE_WRITE;
    if (undo) {
        const int target_kind = bridge_undo_path_kind(relative);
        if (!target_kind || (!opts->fresh && (target_kind != BRIDGE_UNDO_POINTER || !opts->expected)))
            return BRIDGE_WRITE_ERROR;
    }
    if (conflict && (!opts->fresh || opts->expected || !bridge_conflict_path_ok(relative)))
        return BRIDGE_WRITE_ERROR;
    if (trash && (!opts->fresh || opts->expected || bridge_trash_path_kind(relative) == BRIDGE_TRASH_INVALID))
        return BRIDGE_WRITE_ERROR;
    if (opts->mode != -1 || prepare_target(root, relative, &target) != 0) return -1;
    if (!opts->fresh) {
        old = CreateFileW(target.path, GENERIC_READ | GENERIC_WRITE | FILE_READ_ATTRIBUTES | READ_CONTROL,
                          FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                          FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (failed(old) || !ordinary(old, &prior)) goto done;
        if (opts->expected && !matches_bytes(old, &prior, opts->expected, opts->expected_length)) {
            result = BRIDGE_WRITE_CHANGED;
            goto done;
        }
        if (!ordinary_stored_metadata(old, prior.dwFileAttributes)) {
            result = BRIDGE_WRITE_METADATA;
            goto done;
        }
    } else {
        DWORD attrs = GetFileAttributesW(target.path), reason = GetLastError();
        if (attrs != INVALID_FILE_ATTRIBUTES || reason != ERROR_FILE_NOT_FOUND) goto done;
    }
    if (!private_policy(&policy, 0, opts->owner_private)) goto done;
    if (conflict || trash || undo) {
        /* prepare_target keeps this ordinary parent opened without
         * delete sharing. Check its protected ACL before staging. */
        HANDLE vault = CreateFileW(target.parent, FILE_READ_ATTRIBUTES | READ_CONTROL,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                                   FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        const int safe = !failed(vault) && owner_only_handle(vault, policy.user->User.Sid, 1, 1, 1);
        if (!failed(vault)) CloseHandle(vault);
        if (!safe) {
            result = BRIDGE_WRITE_METADATA;
            goto done;
        }
    }
    if (opts->owner_private && !opts->fresh &&
        !owner_only_handle(old, policy.user->User.Sid, 1, 0, 1)) {
        result = BRIDGE_WRITE_METADATA;
        goto done;
    }
    file = create_sibling(target.parent, GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES | READ_CONTROL | WRITE_DAC,
                          &policy.attributes);
    if (failed(file) || !ordinary(file, &current) ||
        !owner_only_handle(file, policy.user->User.Sid, 1, 0, opts->owner_private)) goto done;
    if (opts->fresh) {
        /* A normal copy references actual sibling inheritance. A journal
         * entry explicitly selects the current owner and protected policy
         * even for this empty reference; never restore a broader ACL. */
        reference = create_sibling(target.parent, DELETE | READ_CONTROL | FILE_READ_ATTRIBUTES,
                                   opts->owner_private ? &policy.attributes : NULL);
        if (failed(reference)) goto done;
        if (opts->owner_private &&
            (!owner_only_handle(reference, policy.user->User.Sid, 1, 0, 1) ||
             !same_security(reference, file))) {
            result = BRIDGE_WRITE_METADATA;
            goto done;
        }
    }
    checkpoint(opts, "staged");
    while (at < length) {
        const DWORD size = (DWORD)(length - at > 65536 ? 65536 : length - at);
        DWORD actual = 0;
        if (!WriteFile(file, bytes + at, size, &actual, NULL) || !actual) goto done;
        at += actual;
        checkpoint(opts, "writing");
    }
    if (!FlushFileBuffers(file) || !ordinary(file, &current) ||
        (((uint64_t)current.nFileSizeHigh << 32) | current.nFileSizeLow) != length) goto done;
    if ((!opts->fresh && !SetFileTime(file, &prior.ftCreationTime, NULL, NULL)) ||
        (!opts->owner_private && !apply_final_security(opts->fresh ? reference : old, file)) ||
        (opts->owner_private && (!owner_only_handle(file, policy.user->User.Sid, 1, 0, 1) ||
                                 !same_security(opts->fresh ? reference : old, file))) || !FlushFileBuffers(file)) {
        result = BRIDGE_WRITE_METADATA;
        goto done;
    }
    checkpoint(opts, "before-rename");
    if (!opts->fresh) {
        HANDLE latest = CreateFileW(target.path, FILE_READ_ATTRIBUTES,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        int unchanged = !failed(latest) && ordinary(latest, &current) && same_object(&prior, &current);
        if (!failed(latest)) CloseHandle(latest);
        if (!unchanged || (opts->expected && !matches_bytes(old, &current, opts->expected, opts->expected_length))) {
            if (opts->expected) result = BRIDGE_WRITE_CHANGED;
            goto done;
        }
        CloseHandle(old);
        old = INVALID_HANDLE_VALUE;
    }
    if (!publish(file, target.path, opts->fresh)) goto done;
    result = 0;
    checkpoint(opts, "after-rename");
done:
    if (result == BRIDGE_WRITE_OK) (void)CloseHandle(file);
    else remove_sibling(file);
    remove_sibling(reference);
    if (!failed(old)) CloseHandle(old);
    free(policy.acl);
    free(policy.user);
    drop_target(&target);
    return result;
}

static void free_policy(struct owner_only *policy) {
    free(policy->acl);
    free(policy->user);
}

static HANDLE journal_directory(const char *root, int create, struct bridge_win_target *target, int *state) {
    HANDLE dir = INVALID_HANDLE_VALUE;
    BY_HANDLE_FILE_INFORMATION info;
    struct owner_only policy = {0};
    int ready = bridge_atomic_kind(root, ".bridge");
    *state = -1;
    if (ready == 0) {
        if (!create) {
            *state = 0;
            return INVALID_HANDLE_VALUE;
        }
        if (bridge_atomic_mkdir(root, ".bridge") != 0) return INVALID_HANDLE_VALUE;
    } else if (ready != 2) return INVALID_HANDLE_VALUE;
    if (prepare_target(root, ".bridge/log", target) != 0) return INVALID_HANDLE_VALUE;
    const DWORD inherit = OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE;
    if (!private_policy(&policy, inherit, 1)) goto done;
    dir = CreateFileW(target->path, FILE_READ_ATTRIBUTES | READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE,
                      NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (failed(dir) && GetLastError() == ERROR_FILE_NOT_FOUND) {
        if (!create) {
            *state = 0;
            goto done;
        }
        if (!CreateDirectoryW(target->path, &policy.attributes) && GetLastError() != ERROR_ALREADY_EXISTS) goto done;
        dir = CreateFileW(target->path, FILE_READ_ATTRIBUTES | READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    }
    if (!failed(dir) && GetFileInformationByHandle(dir, &info) &&
        (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
        !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
        owner_only_handle(dir, policy.user->User.Sid, 1, 1, 1)) *state = 1;
done:
    free_policy(&policy);
    if (*state != 1) {
        if (!failed(dir)) CloseHandle(dir);
        drop_target(target);
        return INVALID_HANDLE_VALUE;
    }
    return dir;
}

static int private_log_child(const char *root, const char *relative, int create) {
    struct bridge_win_target log_path, target;
    struct owner_only policy = {0};
    int state = -1, result = -1;
    HANDLE log = journal_directory(root, create, &log_path, &state);
    HANDLE vault = INVALID_HANDLE_VALUE;
    if (state != 1) return state;
    if (prepare_target(root, relative, &target) != 0) goto done_log;
    const DWORD access = FILE_READ_ATTRIBUTES | READ_CONTROL;
    const DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE;
    const DWORD flags = FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT;
    vault = CreateFileW(target.path, access, share, NULL, OPEN_EXISTING, flags, NULL);
    if (failed(vault) && GetLastError() == ERROR_FILE_NOT_FOUND) {
        if (!create) {
            result = 0;
            goto done_target;
        }
        const DWORD inherit = OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE;
        if (!private_policy(&policy, inherit, 1) ||
            (!CreateDirectoryW(target.path, &policy.attributes) && GetLastError() != ERROR_ALREADY_EXISTS))
            goto done_target;
        vault = CreateFileW(target.path, access, share, NULL, OPEN_EXISTING, flags, NULL);
    }
    if (!failed(vault)) {
        BY_HANDLE_FILE_INFORMATION info;
        if (!policy.user && !private_policy(&policy, 0, 0)) goto done_target;
        if (GetFileInformationByHandle(vault, &info) && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
            owner_only_handle(vault, policy.user->User.Sid, 1, 1, 1)) result = 1;
    }
done_target:
    if (!failed(vault)) CloseHandle(vault);
    free_policy(&policy);
    drop_target(&target);
done_log:
    CloseHandle(log);
    drop_target(&log_path);
    return result;
}

int bridge_conflict_private(const char *root, int create) {
    return private_log_child(root, BRIDGE_CONFLICT_DIR, create);
}

int bridge_trash_private(const char *root, int create) {
    return private_log_child(root, BRIDGE_TRASH_DIR, create);
}

int bridge_undo_private(const char *root, int create) {
    return private_log_child(root, BRIDGE_UNDO_DIR, create);
}

int bridge_log_private(const char *root, int create) {
    struct bridge_win_target target;
    int state;
    HANDLE dir = journal_directory(root, create, &target, &state);
    if (state == 1) {
        CloseHandle(dir);
        drop_target(&target);
    }
    return state;
}

int bridge_log_find(const char *root, struct bridge_log_selection *view) {
    struct bridge_win_target target;
    int state, result = -1;
    HANDLE dir = journal_directory(root, 0, &target, &state);
    if (state != 1) return state == 0 ? 0 : -1;
    wchar_t *pattern = join(target.path, L"*");
    if (pattern) {
        WIN32_FIND_DATAW entry;
        HANDLE files = FindFirstFileW(pattern, &entry);
        if (!failed(files)) {
            do {
                char name[BRIDGE_LOG_NAME_CAP] = {0};
                if (wcslen(entry.cFileName) == BRIDGE_LOG_NAME_LENGTH) {
                    for (size_t i = 0; i < BRIDGE_LOG_NAME_LENGTH; ++i)
                        name[i] = entry.cFileName[i] <= 127 ? (char)entry.cFileName[i] : '?';
                }
                if (bridge_log_select(view, name) != 0) goto stop;
            } while (FindNextFileW(files, &entry));
            if (GetLastError() == ERROR_NO_MORE_FILES) result = 0;
stop:
            FindClose(files);
        } else if (GetLastError() == ERROR_FILE_NOT_FOUND) result = 0;
        free(pattern);
    }
    CloseHandle(dir);
    drop_target(&target);
    return result;
}

int bridge_log_read(const char *root, const char *entry, char *out, size_t limit, size_t *size) {
    struct bridge_win_target target;
    struct owner_only policy = {0};
    BY_HANDLE_FILE_INFORMATION info;
    wchar_t *wide = NULL, *path = NULL;
    HANDLE dir, file = INVALID_HANDLE_VALUE;
    int state, result = -1;
    size_t used = 0;
    uint64_t expected;
    DWORD trailing;
    char extra;
    if (!bridge_log_name_ok(entry)) return -1;
    dir = journal_directory(root, 0, &target, &state);
    if (state != 1) return -1;
    wide = wide_utf8(entry);
    path = wide ? join(target.path, wide) : NULL;
    if (!path || !private_policy(&policy, 0, 1)) goto done;
    file = CreateFileW(path, GENERIC_READ | READ_CONTROL, FILE_SHARE_READ,
                       NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (failed(file) || !ordinary(file, &info) ||
        !owner_only_handle(file, policy.user->User.Sid, 1, 0, 1)) goto done;
    expected = ((uint64_t)info.nFileSizeHigh << 32) | info.nFileSizeLow;
    if (expected > limit) goto done;
    while (used < expected) {
        DWORD count, wanted = (DWORD)(expected - used);
        if (!ReadFile(file, out + used, wanted, &count, NULL) || !count) goto done;
        used += count;
    }
    if (ReadFile(file, &extra, 1, &trailing, NULL) && trailing == 0) {
        *size = used;
        result = 0;
    }
done:
    if (!failed(file)) CloseHandle(file);
    CloseHandle(dir);
    drop_target(&target);
    free_policy(&policy);
    free(wide);
    free(path);
    return result;
}
