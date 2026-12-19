/* Account ID input from 3DSRP. Kasumi uses the multi-console store
 * exclusively, so the standalone client's legacy text config is omitted. */
#include "app.h"
#include "pair_store.h"
#include <chiaki/base64.h>

static bool hex_decode(const char *s, uint8_t *out, size_t n) {
	for (size_t i = 0; i < n; i++) {
		int hi, lo;
		char a = s[i * 2], b = s[i * 2 + 1];
		hi = (a >= '0' && a <= '9') ? a - '0' : (a >= 'a' && a <= 'f') ? a - 'a' + 10 :
		     (a >= 'A' && a <= 'F') ? a - 'A' + 10 : -1;
		lo = (b >= '0' && b <= '9') ? b - '0' : (b >= 'a' && b <= 'f') ? b - 'a' + 10 :
		     (b >= 'A' && b <= 'F') ? b - 'A' + 10 : -1;
		if (hi < 0 || lo < 0) return false;
		out[i] = (uint8_t)((hi << 4) | lo);
	}
	return true;
}

/* Accepts the 12-character Base64 form chiaki writes in its own config, or 16
 * hex characters, so either can be pasted in from the host. */
bool cfg_decode_account(const char *s, uint8_t out[8]) {
    if(!s) return false;
    size_t n = strlen(s);
    uint8_t tmp[8] = {0};
    bool ok = false;
    if(n == 16) ok = hex_decode(s, tmp, 8);
    else if(n == 12 && s[11] == '=') {
        size_t size = sizeof(tmp);
        char canonical[13];
        ok = chiaki_base64_decode(s,n,tmp,&size) == CHIAKI_ERR_SUCCESS && size==8 &&
             chiaki_base64_encode(tmp,8,canonical,sizeof(canonical)) == CHIAKI_ERR_SUCCESS &&
             strcmp(s,canonical)==0;
    }
    if(ok) memcpy(out,tmp,8);
    secret_clear(tmp,sizeof(tmp));
    return ok;
}
