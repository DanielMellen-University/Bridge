#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <aclapi.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "atomic_write.h"

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "Windows atomic ACL: %s (%lu)\n", #test, GetLastError()); return 1; } } while (0)

static wchar_t child[MAX_PATH];
static TOKEN_USER *user;
static int private_write_seen;

static void during_write(const char *phase, void *cookie) {
    wchar_t wildcard[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAW data;
    HANDLE search;
    (void)cookie;
    if (strcmp(phase, "writing") != 0) return;
    swprintf(wildcard, MAX_PATH, L"%ls\\.bridge-stage-*", child);
    search = FindFirstFileW(wildcard, &data);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        PSECURITY_DESCRIPTOR descriptor = NULL;
        SECURITY_DESCRIPTOR_CONTROL control;
        DWORD revision;
        PACL dacl = NULL;
        ACCESS_ALLOWED_ACE *ace;
        swprintf(path, MAX_PATH, L"%ls\\%ls", child, data.cFileName);
        if (GetNamedSecurityInfoW(path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                  NULL, NULL, &dacl, NULL, &descriptor) == ERROR_SUCCESS &&
            GetSecurityDescriptorControl(descriptor, &control, &revision) &&
            (control & SE_DACL_PROTECTED) && dacl && dacl->AceCount == 1 &&
            GetAce(dacl, 0, (void **)&ace) && ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
            EqualSid(&ace->SidStart, user->User.Sid))
            private_write_seen = 1;
        if (descriptor) LocalFree(descriptor);
    } while (FindNextFileW(search, &data));
    FindClose(search);
}

static int same_effective_acl(wchar_t *sample, wchar_t *copied) {
    PACL first = NULL, second = NULL;
    PSECURITY_DESCRIPTOR x = NULL, y = NULL;
    int equal = 0;
    if (GetNamedSecurityInfoW(sample, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                             NULL, NULL, &first, NULL, &x) != ERROR_SUCCESS ||
        GetNamedSecurityInfoW(copied, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                             NULL, NULL, &second, NULL, &y) != ERROR_SUCCESS ||
        !first || !second || first->AceCount != second->AceCount) goto done;
    for (DWORD i = 0; i < first->AceCount; ++i) {
        ACE_HEADER *a, *b;
        if (!GetAce(first, i, (void **)&a) || !GetAce(second, i, (void **)&b) ||
            a->AceSize != b->AceSize || memcmp(a, b, a->AceSize) != 0) goto done;
    }
    equal = 1;
done:
    if (x) LocalFree(x);
    if (y) LocalFree(y);
    return equal;
}

int main(int argc, char **argv) {
    wchar_t root[MAX_PATH], sample[MAX_PATH], copied[MAX_PATH], stream[MAX_PATH];
    HANDLE token, file;
    DWORD needed = 0, world_len = SECURITY_MAX_SID_SIZE, wrote;
    unsigned char world[SECURITY_MAX_SID_SIZE], acl_storage[1024];
    ACL *acl = (ACL *)acl_storage;
    const struct bridge_write_options fresh = {-1, 1, during_write, NULL, NULL, 0, NULL, 0};
    const struct bridge_write_options update = {-1, 0, NULL, NULL, NULL, 0, NULL, 0};
    char bytes[12] = {0};
    CHECK(argc == 2);
    CHECK(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, argv[1], -1, root, MAX_PATH));
    CHECK(swprintf(child, MAX_PATH, L"%ls\\child", root) > 0 && CreateDirectoryW(child, NULL));
    CHECK(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token));
    (void)GetTokenInformation(token, TokenUser, NULL, 0, &needed);
    CHECK(needed && (user = malloc(needed)) != NULL);
    CHECK(GetTokenInformation(token, TokenUser, user, needed, &needed));
    CHECK(CloseHandle(token));
    CHECK(CreateWellKnownSid(WinWorldSid, NULL, world, &world_len));
    CHECK(InitializeAcl(acl, sizeof acl_storage, ACL_REVISION));
    CHECK(AddAccessAllowedAceEx(acl, ACL_REVISION, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE,
                                FILE_ALL_ACCESS, user->User.Sid));
    CHECK(AddAccessAllowedAceEx(acl, ACL_REVISION, OBJECT_INHERIT_ACE | INHERIT_ONLY_ACE | NO_PROPAGATE_INHERIT_ACE,
                                FILE_GENERIC_READ, world));
    CHECK(SetNamedSecurityInfoW(child, SE_FILE_OBJECT,
                                DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                NULL, NULL, acl, NULL) == ERROR_SUCCESS);
    CHECK(swprintf(sample, MAX_PATH, L"%ls\\expected.txt", child) > 0);
    file = CreateFileW(sample, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(file != INVALID_HANDLE_VALUE && CloseHandle(file));

    CHECK(bridge_atomic_write(argv[1], "child/copied.txt", "complete", 8, &fresh) == BRIDGE_WRITE_OK);
    CHECK(private_write_seen);
    CHECK(swprintf(copied, MAX_PATH, L"%ls\\copied.txt", child) > 0);
    CHECK(same_effective_acl(sample, copied));

    CHECK(swprintf(stream, MAX_PATH, L"%ls:bridge_fixture", copied) > 0);
    file = CreateFileW(stream, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(file != INVALID_HANDLE_VALUE && WriteFile(file, "side", 4, &wrote, NULL) && wrote == 4 && CloseHandle(file));
    CHECK(bridge_atomic_write(argv[1], "child/copied.txt", "must refuse", 11, &update) == BRIDGE_WRITE_METADATA);
    file = CreateFileW(stream, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(file != INVALID_HANDLE_VALUE && ReadFile(file, bytes, sizeof bytes, &wrote, NULL) && wrote == 4 &&
          memcmp(bytes, "side", 4) == 0 && CloseHandle(file));
    file = CreateFileW(copied, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(file != INVALID_HANDLE_VALUE && ReadFile(file, bytes, sizeof bytes, &wrote, NULL) && wrote == 8 &&
          memcmp(bytes, "complete", 8) == 0 && CloseHandle(file));
    free(user);
    return 0;
}
