#include "two_way_digest.h"
#include <string.h>

int main(void) {
    char digest[BRIDGE_DIGEST_HEX_LENGTH + 1];
    if (!bridge_digest_supported()) return bridge_digest_hex("abc", 3, digest) == -1 ? 0 : 1;
    if (bridge_digest_hex("", 0, digest) ||
        strcmp(digest, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")) return 1;
    if (bridge_digest_hex("abc", 3, digest) ||
        strcmp(digest, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")) return 2;
    if (bridge_digest_hex("a\0b", 3, digest) ||
        strcmp(digest, "59b271ae1bbcb1d31d41929817f4b16fb439eb4f31520b5ad1d5ce98920a7138")) return 3;
    return 0;
}
