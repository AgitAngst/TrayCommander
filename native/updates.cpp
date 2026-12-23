#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#include "release_key.h"

struct Internet {
    HINTERNET h;
    ~Internet() { if (h) WinHttpCloseHandle(h); }
};

// Все запросы начинаются на GitHub. Перенаправления на HTTP запрещены.
extern "C" DWORD update_fetch(bool api,const wchar_t* path,BYTE* out,DWORD limit) {
    Internet session{WinHttpOpen(L"TrayCommander/Windows",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0)};
    if (!session.h || !WinHttpSetTimeouts(session.h,5000,8000,8000,15000)) return 0;
    Internet host{WinHttpConnect(session.h,api ? L"api.github.com" : L"github.com",INTERNET_DEFAULT_HTTPS_PORT,0)};
    if (!host.h) return 0;
    Internet request{WinHttpOpenRequest(host.h,L"GET",path,nullptr,WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE|WINHTTP_FLAG_REFRESH)};
    DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    if (!request.h || !WinHttpSetOption(request.h,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy))
        || !WinHttpSendRequest(request.h,nullptr,0,nullptr,0,0,0)
        || !WinHttpReceiveResponse(request.h,nullptr)) return 0;
    DWORD status=0, size=sizeof(status);
    if (!WinHttpQueryHeaders(request.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
        nullptr,&status,&size,nullptr) || status!=200) return 0;
    DWORD used=0, n=0;
    while (used<limit) {
        if (!WinHttpReadData(request.h,out+used,min(limit-used,65536UL),&n)) return 0;
        if (!n) return used;
        used+=n;
    }
    return 0;
}

static bool hash(const BYTE* data,DWORD len,BYTE* digest) {
    BCRYPT_ALG_HANDLE alg=nullptr;
    if (BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0) return false;
    auto status=BCryptHash(alg,nullptr,0,const_cast<BYTE*>(data),len,digest,32);
    BCryptCloseAlgorithmProvider(alg,0);
    return status>=0;
}

extern "C" bool update_verify(const BYTE* record,DWORD len,const BYTE* exe,DWORD size) {
    if (len<=384+32) return false;
    DWORD body=len-384;
    BYTE digest[32];
    if (!hash(record,body,digest)) return false;
    BCRYPT_ALG_HANDLE alg=nullptr;
    BCRYPT_KEY_HANDLE key=nullptr;
    if (BCryptOpenAlgorithmProvider(&alg,BCRYPT_RSA_ALGORITHM,nullptr,0)<0) return false;
    BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
    bool valid=BCryptImportKeyPair(alg,nullptr,BCRYPT_RSAPUBLIC_BLOB,&key,
        const_cast<BYTE*>(releaseKey),sizeof(releaseKey),0)>=0 &&
        BCryptVerifySignature(key,&padding,digest,32,const_cast<BYTE*>(record+body),384,BCRYPT_PAD_PKCS1)>=0;
    if (key) BCryptDestroyKey(key);
    BCryptCloseAlgorithmProvider(alg,0);
    return valid && (!exe || (size && hash(exe,size,digest) && !memcmp(digest,record+body-32,32)));
}
