/*
===========================================================================
IRON VEIL central-server client integration (MVP).

Implements the player-side HTTP JSON flow against backend/server.py:
  POST /api/v1/auth/dev | /api/v1/auth/steam
  POST /api/v1/queue/join | /api/v1/queue/leave
  GET  /api/v1/queue/status
  GET  /api/v1/servers                 (resolve assignment server_id -> address)
  POST /api/v1/attest/client

The engine has no external HTTP dependency: WinHTTP is used on Windows and
libcurl is loaded dynamically on Unix, mirroring cl_update.c.  Short
network requests run on a background worker thread set up once per process;
explicit console commands use the same helper synchronously.
===========================================================================
*/
#include "client.h"
#include "../qcommon/q_steam.h"

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#include <wchar.h>
#ifdef _MSC_VER
#pragma comment(lib, "winhttp.lib")
#endif
#else
#include <dlfcn.h>
#endif

#define CENTRAL_DEFAULT_URL "http://127.0.0.1:8787"
#define CENTRAL_DEV_STEAMID "76561198000000001"
#define CENTRAL_CONNECT_TIMEOUT_MS 1500
#define CENTRAL_TOTAL_TIMEOUT_MS 3000
#define CENTRAL_RESP_MAX 16384
#define CENTRAL_DIR_MAX 131072
#define CENTRAL_URL_MAX 512
#define CENTRAL_TOKEN_MAX 1024
#define CENTRAL_TICKET_MAX 512
#define CENTRAL_BODY_MAX 1536
#define CENTRAL_HASH_SAMPLE (4 * 1024 * 1024)
#define CENTRAL_ERROR_LOG_MS 15000

static cvar_t* cl_centralEnable;
static cvar_t* cl_centralUrl;
static cvar_t* cl_centralToken;
static cvar_t* cl_centralDevAuth;
static cvar_t* cl_centralPollMs;
static cvar_t* cl_centralRegion;
static cvar_t* cl_centralPingSamples;
static cvar_t* cl_centralSteamTicket;
static cvar_t* cl_centralTicket;
static cvar_t* cl_centralStatus;
static cvar_t* cl_centralAttestToken;
static cvar_t* cl_centralBuildDigest;

/*
=============================================================================
Bounded JSON helpers (backend responses are JSON objects, but we keep the
parser self-contained so cl_central.c has no extra link dependencies).
=============================================================================
*/

static const char* CJ_SkipWs(const char* p, const char* end) {
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
        p++;
    }
    return p;
}

static const char* CJ_SkipString(const char* p, const char* end) {
    if (p >= end || *p != '"') {
        return p;
    }
    p++;
    while (p < end) {
        if (*p == '\\') {
            p += (p + 1 < end) ? 2 : 1;
            continue;
        }
        if (*p == '"') {
            return p + 1;
        }
        p++;
    }
    return end;
}

static const char* CJ_SkipValue(const char* p, const char* end, int depth) {
    if (depth > 32) {
        return end;
    }
    p = CJ_SkipWs(p, end);
    if (p >= end) {
        return end;
    }
    if (*p == '"') {
        return CJ_SkipString(p, end);
    }
    if (*p == '{' || *p == '[') {
        char close = (*p == '{') ? '}' : ']';

        p++;
        while (p < end) {
            p = CJ_SkipWs(p, end);
            if (p >= end) {
                return end;
            }
            if (*p == close) {
                return p + 1;
            }
            if (*p == ',' || *p == ':') {
                p++;
                continue;
            }
            p = CJ_SkipValue(p, end, depth + 1);
        }
        return end;
    }
    while (p < end && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        p++;
    }
    return p;
}

static const char* CJ_ObjectGet(const char* obj, const char* end, const char* key) {
    const char *p, *keyStart, *keyEnd;
    size_t keyLen;

    if (!obj || obj >= end || *obj != '{' || !key) {
        return NULL;
    }
    keyLen = strlen(key);
    p = CJ_SkipWs(obj + 1, end);
    while (p < end && *p != '}') {
        if (*p != '"') {
            p = CJ_SkipValue(p, end, 0);
            p = CJ_SkipWs(p, end);
            if (p < end && *p == ',') {
                p = CJ_SkipWs(p + 1, end);
                continue;
            }
            break;
        }
        keyStart = p + 1;
        p = CJ_SkipString(p, end);
        if (p >= end) {
            return NULL;
        }
        keyEnd = p - 1;
        p = CJ_SkipWs(p, end);
        if (p >= end || *p != ':') {
            return NULL;
        }
        p = CJ_SkipWs(p + 1, end);
        if ((size_t)(keyEnd - keyStart) == keyLen && !strncmp(keyStart, key, keyLen)) {
            return p;
        }
        p = CJ_SkipValue(p, end, 1);
        p = CJ_SkipWs(p, end);
        if (p < end && *p == ',') {
            p = CJ_SkipWs(p + 1, end);
            continue;
        }
        break;
    }
    return NULL;
}

static const char* CJ_ArrayFirst(const char* arr, const char* end) {
    const char* p;

    if (!arr || arr >= end || *arr != '[') {
        return NULL;
    }
    p = CJ_SkipWs(arr + 1, end);
    if (p >= end || *p == ']') {
        return NULL;
    }
    return p;
}

static const char* CJ_ArrayNext(const char* value, const char* end) {
    const char* p;

    if (!value || value >= end) {
        return NULL;
    }
    p = CJ_SkipValue(value, end, 0);
    p = CJ_SkipWs(p, end);
    if (p < end && *p == ',') {
        p = CJ_SkipWs(p + 1, end);
        if (p < end && *p != ']') {
            return p;
        }
    }
    return NULL;
}

static int CJ_Hex4(const char* p, const char* end) {
    int v = 0, i;

    if (end - p < 4) {
        return -1;
    }
    for (i = 0; i < 4; i++) {
        int c = (unsigned char)p[i];

        v <<= 4;
        if (c >= '0' && c <= '9') {
            v |= c - '0';
        } else if (c >= 'a' && c <= 'f') {
            v |= c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            v |= c - 'A' + 10;
        } else {
            return -1;
        }
    }
    return v;
}

static qboolean CJ_ValueText(const char* v, const char* end, char* out, int size) {
    int n = 0;

    if (!out || size <= 0) {
        return qfalse;
    }
    out[0] = '\0';
    if (!v || v >= end) {
        return qfalse;
    }
    if (*v != '"') {
        while (v < end && *v != ',' && *v != '}' && *v != ']' && *v != ' ' && *v != '\t' && *v != '\r' && *v != '\n') {
            if (n < size - 1) {
                out[n++] = *v;
            }
            v++;
        }
        out[n] = '\0';
        return (qboolean)(n > 0);
    }
    v++;
    while (v < end && *v != '"' && n < size - 4) {
        int c = (unsigned char)*v;

        if (c != '\\') {
            out[n++] = (c >= 0x20) ? (char)c : ' ';
            v++;
            continue;
        }
        v++;
        if (v >= end) {
            break;
        }
        switch (*v) {
            case 'n':
            case 'r':
            case 't':
            case 'b':
            case 'f':
                out[n++] = ' ';
                break;
            case 'u': {
                int cp = CJ_Hex4(v + 1, end);

                if (cp < 0) {
                    v++;
                    continue;
                }
                v += 4;
                if (cp < 0x20 || (cp >= 0xd800 && cp <= 0xdfff)) {
                    out[n++] = ' ';
                } else if (cp < 0x80) {
                    out[n++] = (char)cp;
                } else if (cp < 0x800) {
                    out[n++] = (char)(0xc0 | (cp >> 6));
                    out[n++] = (char)(0x80 | (cp & 0x3f));
                } else {
                    out[n++] = (char)(0xe0 | (cp >> 12));
                    out[n++] = (char)(0x80 | ((cp >> 6) & 0x3f));
                    out[n++] = (char)(0x80 | (cp & 0x3f));
                }
                break;
            }
            default:
                out[n++] = *v;
                break;
        }
        v++;
    }
    out[n] = '\0';
    return (qboolean)(n >= 0);
}

static qboolean CJ_GetString(const char* v, const char* end, char* out, int size) {
    if (!out || size <= 0) {
        return qfalse;
    }
    out[0] = '\0';
    if (!v || v >= end || *v != '"') {
        return qfalse;
    }
    return CJ_ValueText(v, end, out, size);
}

static qboolean CJ_GetStringMember(const char* obj, const char* end, const char* key, char* out, int size) {
    const char* v = CJ_ObjectGet(obj, end, key);

    if (!out || size <= 0) {
        return qfalse;
    }
    out[0] = '\0';
    return CJ_GetString(v, end, out, size);
}

static long CJ_GetLongMember(const char* obj, const char* end, const char* key) {
    const char* v = CJ_ObjectGet(obj, end, key);
    char buf[64];

    if (!v || v >= end) {
        return 0;
    }
    if (*v == '"') {
        if (!CJ_GetString(v, end, buf, sizeof(buf))) {
            return 0;
        }
    } else {
        if (!CJ_ValueText(v, end, buf, sizeof(buf))) {
            return 0;
        }
    }
    return strtol(buf, NULL, 10);
}

static qboolean CJ_IsTrue(const char* v, const char* end) {
    if (!v || v >= end) {
        return qfalse;
    }
    return (qboolean)(*v == 't' || *v == 'T' || *v == '1');
}

/*
=============================================================================
Small string / JSON escaping helpers
=============================================================================
*/

static int CL_CentralEscape(const char* in, char* out, int outSize) {
    static const char hex[] = "0123456789abcdef";
    int n = 0;

    if (!out || outSize <= 0) {
        return -1;
    }
    out[0] = '\0';
    if (!in) {
        return 0;
    }
    for (; *in; in++) {
        unsigned char c = (unsigned char)*in;

        if (c == '"' || c == '\\') {
            if (n + 2 >= outSize) {
                return -1;
            }
            out[n++] = '\\';
            out[n++] = (char)c;
        } else if (c == '\n' || c == '\r' || c == '\t') {
            if (n + 2 >= outSize) {
                return -1;
            }
            out[n++] = '\\';
            out[n++] = (c == '\n') ? 'n' : (c == '\r') ? 'r' : 't';
        } else if (c < 0x20) {
            if (n + 6 >= outSize) {
                return -1;
            }
            out[n++] = '\\';
            out[n++] = 'u';
            out[n++] = '0';
            out[n++] = '0';
            out[n++] = hex[(c >> 4) & 0xf];
            out[n++] = hex[c & 0xf];
        } else {
            if (n + 1 >= outSize) {
                return -1;
            }
            out[n++] = (char)c;
        }
    }
    out[n] = '\0';
    return n;
}

static qboolean CL_CentralSanitizeToken(const char* in, char* out, int outSize) {
    int n = 0;

    if (!out || outSize <= 0) {
        return qfalse;
    }
    out[0] = '\0';
    if (!in) {
        return qfalse;
    }
    for (; *in; in++) {
        unsigned char c = (unsigned char)*in;

        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - 'A' + 'a');
        }
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.') {
            if (n + 1 >= outSize) {
                break;
            }
            out[n++] = (char)c;
        }
    }
    out[n] = '\0';
    return (qboolean)(n > 0);
}

/*
=============================================================================
Platform HTTP(S) helper: WinHTTP (Windows) / dynamic libcurl (Unix)
=============================================================================
*/

static qboolean CL_CentralPlatformRequest(const char* method, const char* url, const char* body, const char* token,
                                          char* out, int outSize, int* statusCode) {
#ifdef _WIN32
    URL_COMPONENTS uc;
    wchar_t wurl[1024], host[256], path[2048], extra[1024], fullPath[3072];
    wchar_t wheaders[4096];
    char headers[4096];
    const wchar_t* wmethod;
    HINTERNET session = NULL, connect = NULL, request = NULL;
    DWORD status = 0, statusLen = sizeof(status), got = 0;
    DWORD flags = 0, bodyLen = body ? (DWORD)strlen(body) : 0;
    char chunk[4096];
    qboolean ok = qfalse;
    int used = 0;

    if (out && outSize > 0) {
        out[0] = '\0';
    }
    if (statusCode) {
        *statusCode = 0;
    }
    if (!url || !out || outSize <= 0) {
        return qfalse;
    }
    if (!MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, ARRAY_LEN(wurl))) {
        return qfalse;
    }
    wurl[ARRAY_LEN(wurl) - 1] = L'\0';
    memset(&uc, 0, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host;
    uc.dwHostNameLength = ARRAY_LEN(host);
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = ARRAY_LEN(path);
    uc.lpszExtraInfo = extra;
    uc.dwExtraInfoLength = ARRAY_LEN(extra);
    if (!WinHttpCrackUrl(wurl, 0, 0, &uc) ||
        (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS)) {
        return qfalse;
    }
    wcsncpy(fullPath, path, ARRAY_LEN(fullPath) - 1);
    fullPath[ARRAY_LEN(fullPath) - 1] = L'\0';
    wcsncat(fullPath, extra, ARRAY_LEN(fullPath) - 1 - wcslen(fullPath));

    headers[0] = '\0';
    Q_strcat(headers, sizeof(headers), "Accept: application/json\r\n");
    if (body) {
        Q_strcat(headers, sizeof(headers), "Content-Type: application/json\r\n");
    }
    if (token && token[0] && !strchr(token, '\r') && !strchr(token, '\n')) {
        Q_strcat(headers, sizeof(headers), "Authorization: Bearer ");
        Q_strcat(headers, sizeof(headers), token);
        Q_strcat(headers, sizeof(headers), "\r\n");
    }
    if (!MultiByteToWideChar(CP_UTF8, 0, headers, -1, wheaders, ARRAY_LEN(wheaders))) {
        return qfalse;
    }
    wheaders[ARRAY_LEN(wheaders) - 1] = L'\0';

    wmethod = (method && !Q_stricmp(method, "POST")) ? L"POST" : L"GET";
    flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;

    session = WinHttpOpen(L"ironveil-central", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS, 0);
    if (session) {
        WinHttpSetTimeouts(session, CENTRAL_CONNECT_TIMEOUT_MS, CENTRAL_CONNECT_TIMEOUT_MS, CENTRAL_TOTAL_TIMEOUT_MS,
                           CENTRAL_TOTAL_TIMEOUT_MS);
        connect = WinHttpConnect(session, host, uc.nPort, 0);
    }
    if (connect) {
        request = WinHttpOpenRequest(connect, wmethod, fullPath, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                     flags);
    }
    if (request) {
        BOOL sent;

        if (body) {
            sent = WinHttpSendRequest(request, wheaders, (DWORD)-1L, (LPVOID)body, bodyLen, bodyLen, 0);
        } else {
            sent = WinHttpSendRequest(request, wheaders, (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
        }
        if (sent && WinHttpReceiveResponse(request, NULL) &&
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusLen, WINHTTP_NO_HEADER_INDEX)) {
            ok = qtrue;
            if (statusCode) {
                *statusCode = (int)status;
            }
            while (WinHttpReadData(request, chunk, sizeof(chunk), &got) && got > 0) {
                int copy = (int)got;

                if (used + copy > outSize - 1) {
                    copy = outSize - 1 - used;
                }
                if (copy > 0) {
                    Com_Memcpy(out + used, chunk, copy);
                    used += copy;
                }
            }
            out[used] = '\0';
        }
    }
    if (request) {
        WinHttpCloseHandle(request);
    }
    if (connect) {
        WinHttpCloseHandle(connect);
    }
    if (session) {
        WinHttpCloseHandle(session);
    }
    return ok;
#else
    typedef struct {
        char* buf;
        int size;
        int used;
    } centralSink_t;
    static const char* const names[] = {"libcurl.so.4", "libcurl.so", "libcurl.4.dylib",
                                        "/usr/lib/libcurl.4.dylib", "libcurl.dylib"};
    void* (*easyInit)(void);
    int (*easySetopt)(void*, int, ...);
    int (*easyPerform)(void*);
    int (*easyGetinfo)(void*, int, ...);
    void (*easyCleanup)(void*);
    void* (*slistAppend)(void*, const char*);
    void (*slistFree)(void*);
    void* lib = NULL;
    void* curl = NULL;
    void* slist = NULL;
    long code = 0;
    qboolean ok = qfalse;
    int i;
    centralSink_t sink;
    char authHeader[CENTRAL_TOKEN_MAX + 32];

    (void)method;
    (void)body;
    if (out && outSize > 0) {
        out[0] = '\0';
    }
    if (statusCode) {
        *statusCode = 0;
    }
    if (!url || !out || outSize <= 0) {
        return qfalse;
    }
    if (Q_strncmp(url, "http://", 7) && Q_strncmp(url, "https://", 8)) {
        return qfalse;
    }
    for (i = 0; i < (int)ARRAY_LEN(names) && !lib; i++) {
        lib = dlopen(names[i], RTLD_NOW);
    }
    if (!lib) {
        return qfalse;
    }
    *(void**)&easyInit = dlsym(lib, "curl_easy_init");
    *(void**)&easySetopt = dlsym(lib, "curl_easy_setopt");
    *(void**)&easyPerform = dlsym(lib, "curl_easy_perform");
    *(void**)&easyGetinfo = dlsym(lib, "curl_easy_getinfo");
    *(void**)&easyCleanup = dlsym(lib, "curl_easy_cleanup");
    *(void**)&slistAppend = dlsym(lib, "curl_slist_append");
    *(void**)&slistFree = dlsym(lib, "curl_slist_free_all");
    if (easyInit && easySetopt && easyPerform && easyGetinfo && easyCleanup && (curl = easyInit()) != NULL) {
        sink.buf = out;
        sink.size = outSize;
        sink.used = 0;
        easySetopt(curl, 10002 /* URL */, url);
        easySetopt(curl, 13 /* TIMEOUT */, (long)3);
        easySetopt(curl, 155 /* TIMEOUT_MS */, (long)CENTRAL_TOTAL_TIMEOUT_MS);
        easySetopt(curl, 156 /* CONNECTTIMEOUT_MS */, (long)CENTRAL_CONNECT_TIMEOUT_MS);
        easySetopt(curl, 99 /* NOSIGNAL */, 1L);
        easySetopt(curl, 10018 /* USERAGENT */, "ironveil-central");
        if (method && !Q_stricmp(method, "POST")) {
            easySetopt(curl, 47 /* POST */, 1L);
            easySetopt(curl, 10015 /* POSTFIELDS */, body ? body : "");
            easySetopt(curl, 60 /* POSTFIELDSIZE */, (long)(body ? strlen(body) : 0));
        }
        if (slistAppend && slistFree) {
            slist = slistAppend(slist, "Accept: application/json");
            if (method && !Q_stricmp(method, "POST")) {
                slist = slistAppend(slist, "Content-Type: application/json");
            }
            if (token && token[0] && !strchr(token, '\r') && !strchr(token, '\n')) {
                Com_sprintf(authHeader, sizeof(authHeader), "Authorization: Bearer %s", token);
                slist = slistAppend(slist, authHeader);
            }
            if (slist) {
                easySetopt(curl, 10023 /* HTTPHEADER */, slist);
            }
        }
        ok = (easyPerform(curl) == 0 && easyGetinfo(curl, 0x200002 /* RESPONSE_CODE */, &code) == 0)
                 ? qtrue
                 : qfalse;
        if (ok) {
            sink.buf[sink.used] = '\0';
            if (statusCode) {
                *statusCode = (int)code;
            }
        }
        if (slist && slistFree) {
            slistFree(slist);
        }
        easyCleanup(curl);
    }
    dlclose(lib);
    return ok;
#endif
}

static qboolean CL_CentralUrlValid(const char* url) {
    const char* p;

    if (!url || !url[0] || strlen(url) >= CENTRAL_URL_MAX - 64) {
        return qfalse;
    }
    if (Q_strncmp(url, "http://", 7) && Q_strncmp(url, "https://", 8)) {
        return qfalse;
    }
    for (p = url; *p; p++) {
        unsigned char c = (unsigned char)*p;

        if (c <= 0x20 || c == 0x7f || c == '\r' || c == '\n') {
            return qfalse;
        }
    }
    return qtrue;
}

static qboolean CL_CentralRequest(const char* baseUrl, const char* path, const char* method, const char* body,
                                  const char* token, char* out, int outSize, int* statusCode) {
    char url[1024];
    int baseLen, n;

    if (out && outSize > 0) {
        out[0] = '\0';
    }
    if (statusCode) {
        *statusCode = 0;
    }
    if (!CL_CentralUrlValid(baseUrl) || !path) {
        return qfalse;
    }
    baseLen = (int)strlen(baseUrl);
    while (baseLen > 0 && baseUrl[baseLen - 1] == '/') {
        baseLen--;
    }
    if (baseLen >= (int)sizeof(url) - 4) {
        return qfalse;
    }
    Com_Memcpy(url, baseUrl, baseLen);
    n = baseLen;
    if (path[0] && path[0] != '/') {
        url[n++] = '/';
    }
    if (n + (int)strlen(path) >= (int)sizeof(url)) {
        return qfalse;
    }
    Q_strncpyz(url + n, path, sizeof(url) - n);
    for (n = 0; url[n]; n++) {
        if (url[n] == '\r' || url[n] == '\n') {
            return qfalse;
        }
    }
    return CL_CentralPlatformRequest(method, url, body, token, out, outSize, statusCode);
}

/*
=============================================================================
State helpers
=============================================================================
*/

typedef struct {
    char playerId[64];
    char name[128];
} centralSession_t;

static centralSession_t centralSession;

static void CL_CentralSetStatus(const char* status) { Cvar_Set("cl_centralStatus", status ? status : ""); }

static qboolean CL_CentralSetStatusChanged(const char* status) {
    const char* old = Cvar_VariableString("cl_centralStatus");

    if (status && old && !strcmp(old, status)) {
        return qfalse;
    }
    Cvar_Set("cl_centralStatus", status ? status : "");
    return qtrue;
}

static void CL_CentralSetTicket(const char* ticket) { Cvar_Set("cl_centralTicket", ticket ? ticket : ""); }

static const char* CL_CentralToken(void) {
    const char* t = Cvar_VariableString("cl_centralToken");

    return t ? t : "";
}

static const char* CL_CentralErrorText(const char* body, char* out, int outSize) {
    const char* end = body ? body + strlen(body) : NULL;
    const char* v;
    char err[96] = "", msg[128] = "";

    if (!out || outSize <= 0) {
        return "";
    }
    out[0] = '\0';
    if (!body || !end) {
        return out;
    }
    v = CJ_ObjectGet(body, end, "error");
    if (v && *v == '"') {
        CJ_GetString(v, end, err, sizeof(err));
    }
    v = CJ_ObjectGet(body, end, "message");
    if (v && *v == '"') {
        CJ_GetString(v, end, msg, sizeof(msg));
    }
    if (err[0] && msg[0]) {
        Com_sprintf(out, outSize, "%s: %s", err, msg);
    } else if (err[0]) {
        Com_sprintf(out, outSize, "%s", err);
    } else if (msg[0]) {
        Com_sprintf(out, outSize, "%s", msg);
    }
    return out;
}

/*
=============================================================================
Player identity / auth
=============================================================================
*/

static void CL_CentralSteamId(char* out, int outSize) {
    const char* cvar = Cvar_VariableString("cl_steamId");
    unsigned long long sid = 0;
    const char* p;

    if (!out || outSize <= 0) {
        return;
    }
    out[0] = '\0';
    if (cvar && cvar[0] && strcmp(cvar, "0")) {
        qboolean valid = qtrue;

        for (p = cvar; *p; p++) {
            unsigned char c = (unsigned char)*p;

            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' ||
                  c == ':' || c == '-' || c == '.')) {
                valid = qfalse;
                break;
            }
        }
        if (valid && strlen(cvar) < 64) {
            Q_strncpyz(out, cvar, outSize);
            return;
        }
    }
    if (cvar && cvar[0]) {
        sid = strtoull(cvar, NULL, 10);
    }
    if (!sid) {
        sid = Steam_ClientSteamID();
    }
    if (!sid) {
        Q_strncpyz(out, CENTRAL_DEV_STEAMID, outSize);
        return;
    }
    Com_sprintf(out, outSize, "%llu", sid);
}

static void CL_CentralPlayerName(char* out, int outSize) {
    const char* steamName = Steam_PlayerName();
    const char* name = (steamName && steamName[0]) ? steamName : Cvar_VariableString("name");

    if (!out || outSize <= 0) {
        return;
    }
    if (!name || !name[0]) {
        name = "Player";
    }
    Q_strncpyz(out, name, outSize > 64 ? 64 : outSize);
}

static qboolean CL_CentralEnsureAuth(const char* who, qboolean print);

static qboolean CL_CentralAuthInternal(qboolean print) {
    char body[CENTRAL_BODY_MAX];
    char steamId[64], name[128], nameEsc[512], ticketEsc[512], resp[CENTRAL_RESP_MAX];
    char token[CENTRAL_TOKEN_MAX], respName[128], expires[64];
    char ticket[CENTRAL_TOKEN_MAX];
    int code = 0;
    const char* end;
    const char* v;
    qboolean dev = (qboolean)(cl_centralDevAuth && cl_centralDevAuth->integer);
    const char* url = Cvar_VariableString("cl_centralUrl");
    const char* path;

    if (!CL_CentralUrlValid(url)) {
        Com_Printf("central_auth: invalid cl_centralUrl '%s' (expected http:// or https:// URL)\n",
                   url ? url : "");
        CL_CentralSetStatus("error: invalid url");
        return qfalse;
    }
    CL_CentralSteamId(steamId, sizeof(steamId));
    CL_CentralPlayerName(name, sizeof(name));
    if (CL_CentralEscape(name, nameEsc, sizeof(nameEsc)) < 0) {
        Com_Printf("central_auth: player name is too long\n");
        CL_CentralSetStatus("error: name too long");
        return qfalse;
    }

    if (dev) {
        path = "/api/v1/auth/dev";
        Com_sprintf(body, sizeof(body), "{\"steamid\":\"%s\",\"name\":\"%s\"}", steamId, nameEsc);
    } else {
        const char* steamCvar = Cvar_VariableString("cl_centralSteamTicket");

        ticket[0] = '\0';
        if (!steamCvar || !steamCvar[0]) {
            steamCvar = Cvar_VariableString("cl_centraSteamTicket");
        }
        if (steamCvar && steamCvar[0]) {
            Q_strncpyz(ticket, steamCvar, sizeof(ticket));
        } else {
            byte rawTicket[1024];
            int len = Steam_AuthTicket(rawTicket, sizeof(rawTicket));

            if (len > 0) {
                int i, max = len > 256 ? 256 : len;

                for (i = 0; i < max; i++) {
                    Com_sprintf(ticket + i * 2, 3, "%02x", rawTicket[i]);
                }
                ticket[max * 2] = '\0';
            }
        }
        if (!ticket[0]) {
            Com_Printf("central_auth: cl_centralDevAuth is 0 and no Steam auth ticket is available; "
                       "set cl_centralSteamTicket (or enable cl_centralDevAuth 1 for local dev)\n");
            CL_CentralSetStatus("error: no steam ticket");
            return qfalse;
        }
        if (CL_CentralEscape(ticket, ticketEsc, sizeof(ticketEsc)) < 0) {
            Com_Printf("central_auth: Steam ticket is too long\n");
            CL_CentralSetStatus("error: ticket too long");
            return qfalse;
        }
        path = "/api/v1/auth/steam";
        Com_sprintf(body, sizeof(body), "{\"steamid\":\"%s\",\"ticket\":\"%s\",\"name\":\"%s\"}", steamId,
                    ticketEsc, nameEsc);
    }

    if (!CL_CentralRequest(url, path, "POST", body, NULL, resp, sizeof(resp), &code)) {
        if (print) {
            Com_Printf("central_auth: request to %s failed (server unreachable or timeout)\n", url);
        }
        CL_CentralSetStatus("error: offline");
        return qfalse;
    }
    if (code < 200 || code >= 300) {
        char err[160];
        CL_CentralErrorText(resp, err, sizeof(err));
        if (print) {
            Com_Printf("central_auth: HTTP %i %s\n", code, err);
        }
        if (code == 401 || code == 403) {
            CL_CentralSetStatus("error: auth rejected");
        } else {
            CL_CentralSetStatus("error: auth failed");
        }
        return qfalse;
    }
    end = resp + strlen(resp);
    if (!CJ_GetStringMember(resp, end, "token", token, sizeof(token)) || !token[0]) {
        if (print) {
            Com_Printf("central_auth: response did not contain a session token\n");
        }
        CL_CentralSetStatus("error: auth response");
        return qfalse;
    }
    respName[0] = '\0';
    (void)CJ_GetStringMember(resp, end, "name", respName, sizeof(respName));
    expires[0] = '\0';
    v = CJ_ObjectGet(resp, end, "expires_in");
    if (v && v < end) {
        char tmp[64];

        if (CJ_ValueText(v, end, tmp, sizeof(tmp))) {
            Q_strncpyz(expires, tmp, sizeof(expires));
        }
    }
    Cvar_Set("cl_centralToken", token);
    Q_strncpyz(centralSession.playerId, steamId, sizeof(centralSession.playerId));
    Q_strncpyz(centralSession.name, respName[0] ? respName : name, sizeof(centralSession.name));
    CL_CentralSetStatus("authenticated");
    if (print) {
        Com_Printf("central_auth: authenticated as %s (%s) via %s%s%s%s\n", steamId,
                   centralSession.name[0] ? centralSession.name : name, dev ? "dev" : "steam",
                   expires[0] ? ", expires in " : "", expires[0] ? expires : "", expires[0] ? "s" : "");
    }
    return qtrue;
}

static qboolean CL_CentralEnsureAuth(const char* who, qboolean print) {
    const char* token = CL_CentralToken();

    if (token && token[0]) {
        return qtrue;
    }
    if (cl_centralDevAuth && cl_centralDevAuth->integer) {
        return CL_CentralAuthInternal(print);
    }
    if (print) {
        Com_Printf("%s: not authenticated; run central_auth first (or set cl_centralDevAuth 1)\n", who);
    }
    CL_CentralSetStatus("error: not authenticated");
    return qfalse;
}

static void CL_CentralAuth_f(void) { (void)CL_CentralAuthInternal(qtrue); }

/*
=============================================================================
Background queue-status poll worker
=============================================================================
*/

typedef struct {
    void* mutex;
    qboolean running;
    qboolean active;
    qboolean pollRequested;
    qboolean requestInFlight;
    qboolean resultPending;
    int generation;
    char url[CENTRAL_URL_MAX];
    char token[CENTRAL_TOKEN_MAX];
    char ticket[CENTRAL_TICKET_MAX];
    qboolean resultNetOk;
    int resultHttpStatus;
    int resultGeneration;
    char resultBody[CENTRAL_RESP_MAX];
} centralShared_t;

static centralShared_t centralShared;
static qboolean centralThreadStarted;
static qboolean centralPolling;
static int centralPollGeneration;
static int centralLastPollMs;
static int centralLastErrorLogMs;
static char centralPollBody[CENTRAL_RESP_MAX];
static char centralDirBody[CENTRAL_DIR_MAX];
static char centralReqBody[CENTRAL_BODY_MAX];
static char centralRespBody[CENTRAL_RESP_MAX];

static void CL_CentralLock(void) {
    if (centralShared.mutex) {
        Sys_MutexLock(centralShared.mutex);
    }
}

static void CL_CentralUnlock(void) {
    if (centralShared.mutex) {
        Sys_MutexUnlock(centralShared.mutex);
    }
}

static void CL_CentralPollThread(void* unused) {
    static char localBase[CENTRAL_URL_MAX];
    static char localToken[CENTRAL_TOKEN_MAX];
    static char localBody[CENTRAL_RESP_MAX];
    int localStatus = 0, localGen = 0;
    qboolean doRequest;
    qboolean netOk;

    (void)unused;
    for (;;) {
        doRequest = qfalse;
        localBase[0] = '\0';
        localToken[0] = '\0';
        CL_CentralLock();
        if (centralShared.running && centralShared.active && centralShared.pollRequested &&
            !centralShared.requestInFlight && !centralShared.resultPending && centralShared.url[0] &&
            centralShared.ticket[0] && centralShared.token[0]) {
            Q_strncpyz(localBase, centralShared.url, sizeof(localBase));
            Q_strncpyz(localToken, centralShared.token, sizeof(localToken));
            localGen = centralShared.generation;
            centralShared.pollRequested = qfalse;
            centralShared.requestInFlight = qtrue;
            doRequest = qtrue;
        }
        CL_CentralUnlock();
        if (!doRequest) {
            Sys_Sleep(50);
            continue;
        }
        netOk = CL_CentralRequest(localBase, "/api/v1/queue/status", "GET", NULL, localToken, localBody,
                                  sizeof(localBody), &localStatus);
        CL_CentralLock();
        if (centralShared.active && localGen == centralShared.generation) {
            centralShared.resultNetOk = netOk;
            centralShared.resultHttpStatus = localStatus;
            centralShared.resultGeneration = localGen;
            if (netOk) {
                Q_strncpyz(centralShared.resultBody, localBody, sizeof(centralShared.resultBody));
            } else {
                centralShared.resultBody[0] = '\0';
            }
            centralShared.resultPending = qtrue;
        }
        centralShared.requestInFlight = qfalse;
        CL_CentralUnlock();
    }
}

static void CL_CentralCancelPollState(qboolean clearTicket) {
    centralPollGeneration++;
    centralPolling = qfalse;
    if (clearTicket) {
        CL_CentralSetTicket("");
    }
    CL_CentralLock();
    centralShared.generation = centralPollGeneration;
    centralShared.pollRequested = qfalse;
    centralShared.resultPending = qfalse;
    centralShared.requestInFlight = qfalse;
    CL_CentralUnlock();
}

static void CL_CentralStartPollState(void) {
    centralPollGeneration++;
    centralPolling = qtrue;
    centralLastPollMs = cls.realtime;
    centralLastErrorLogMs = 0;
    CL_CentralLock();
    centralShared.generation = centralPollGeneration;
    centralShared.pollRequested = qfalse;
    centralShared.resultPending = qfalse;
    CL_CentralUnlock();
}

/*
=============================================================================
Directory lookup and queue status handling
=============================================================================
*/

static qboolean CL_CentralServerAddressValid(const char* address) {
    int i, colon = 0;

    if (!address || !address[0] || strlen(address) >= 128) {
        return qfalse;
    }
    for (i = 0; address[i]; i++) {
        unsigned char c = (unsigned char)address[i];

        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-' ||
              c == '_' || c == ':' || c == '[' || c == ']')) {
            return qfalse;
        }
        if (c == ':') {
            colon++;
        }
    }
    return (qboolean)(colon > 0);
}

static qboolean CL_CentralResolveServer(const char* serverId, char* address, int addressSize) {
    const char* url = Cvar_VariableString("cl_centralUrl");
    int code = 0, port;
    const char* end;
    const char* servers;
    const char* s;
    char sid[128], addr[128], ip[128], field[128];

    if (!address || addressSize <= 0) {
        return qfalse;
    }
    address[0] = '\0';
    if (!serverId || !serverId[0] || !CL_CentralUrlValid(url)) {
        return qfalse;
    }
    if (!CL_CentralRequest(url, "/api/v1/servers?include_stale=1&limit=500", "GET", NULL, NULL, centralDirBody,
                           sizeof(centralDirBody), &code)) {
        return qfalse;
    }
    if (code < 200 || code >= 300) {
        return qfalse;
    }
    end = centralDirBody + strlen(centralDirBody);
    servers = CJ_ObjectGet(centralDirBody, end, "servers");
    for (s = CJ_ArrayFirst(servers, end); s; s = CJ_ArrayNext(s, end)) {
        if (!s || *s != '{') {
            continue;
        }
        if (!CJ_GetStringMember(s, end, "server_id", sid, sizeof(sid)) || strcmp(sid, serverId)) {
            continue;
        }
        addr[0] = '\0';
        if (CJ_GetStringMember(s, end, "address", addr, sizeof(addr)) && CL_CentralServerAddressValid(addr)) {
            Q_strncpyz(address, addr, addressSize);
            return qtrue;
        }
        ip[0] = '\0';
        port = (int)CJ_GetLongMember(s, end, "port");
        if (CJ_GetStringMember(s, end, "ip", ip, sizeof(ip)) && ip[0] && port > 0 && port < 65536) {
            Com_sprintf(field, sizeof(field), "%s:%i", ip, port);
            if (CL_CentralServerAddressValid(field)) {
                Q_strncpyz(address, field, addressSize);
                return qtrue;
            }
        }
    }
    return qfalse;
}

static void CL_CentralProcessStatus(const char* body, qboolean verbose) {
    const char* end;
    char state[64] = "", queueId[128] = "";
    char assignmentId[128] = "", serverId[128] = "", matchId[128] = "", mapName[96] = "";
    char mode[64] = "", ruleset[64] = "", joinTicket[768] = "", address[128] = "", status[256];
    const char* assignment;
    const char* value;
    long position = 0, queueSize = 0;
    double waitSeconds = 0.0, timeoutSeconds = 0.0;
    qboolean changed;

    if (!body || !body[0]) {
        return;
    }
    end = body + strlen(body);
    {
        const char* okValue = CJ_ObjectGet(body, end, "ok");

        if (okValue && !CJ_IsTrue(okValue, end)) {
            char err[160];

            CL_CentralErrorText(body, err, sizeof(err));
            changed = CL_CentralSetStatusChanged("error: central response");
            if (verbose || changed) {
                Com_Printf("central: request rejected: %s\n", err[0] ? err : "ok=false");
            }
            CL_CentralSetTicket("");
            centralPolling = qfalse;
            return;
        }
    }
    (void)CJ_GetStringMember(body, end, "state", state, sizeof(state));
    (void)CJ_GetStringMember(body, end, "queue_id", queueId, sizeof(queueId));
    (void)CJ_GetStringMember(body, end, "match_id", matchId, sizeof(matchId));
    position = CJ_GetLongMember(body, end, "position");
    queueSize = CJ_GetLongMember(body, end, "queue_size");
    value = CJ_ObjectGet(body, end, "wait_seconds");
    if (value) {
        char tmp[64];

        if (CJ_ValueText(value, end, tmp, sizeof(tmp))) {
            waitSeconds = atof(tmp);
        }
    }
    value = CJ_ObjectGet(body, end, "timeout_seconds");
    if (value) {
        char tmp[64];

        if (CJ_ValueText(value, end, tmp, sizeof(tmp))) {
            timeoutSeconds = atof(tmp);
        }
    }
    if (!state[0]) {
        return;
    }

    if (!strcmp(state, "waiting")) {
        if (queueId[0] && !Cvar_VariableString("cl_centralTicket")[0]) {
            CL_CentralSetTicket(queueId);
        }
        if (position > 0 && queueSize > 0) {
            Com_sprintf(status, sizeof(status), "waiting %li/%li", position, queueSize);
        } else {
            Q_strncpyz(status, "waiting", sizeof(status));
        }
        changed = CL_CentralSetStatusChanged(status);
        if (!centralPolling) {
            CL_CentralStartPollState();
        }
        if (verbose || changed) {
            Com_Printf("central: state=waiting ticket=%s position=%li/%li wait=%.1fs timeout=%.1fs\n",
                       queueId[0] ? queueId : Cvar_VariableString("cl_centralTicket"), position, queueSize, waitSeconds,
                       timeoutSeconds);
        }
        return;
    }

    if (!strcmp(state, "matched")) {
        assignment = CJ_ObjectGet(body, end, "assignment");
        if (!assignment || assignment >= end || *assignment != '{') {
            const char* match = CJ_ObjectGet(body, end, "match");

            assignment = match ? CJ_ObjectGet(match, end, "assignment") : NULL;
        }
        joinTicket[0] = '\0';
        if (assignment && assignment < end && *assignment == '{') {
            (void)CJ_GetStringMember(assignment, end, "assignment_id", assignmentId, sizeof(assignmentId));
            (void)CJ_GetStringMember(assignment, end, "server_id", serverId, sizeof(serverId));
            (void)CJ_GetStringMember(assignment, end, "match_id", matchId, sizeof(matchId));
            (void)CJ_GetStringMember(assignment, end, "map", mapName, sizeof(mapName));
            (void)CJ_GetStringMember(assignment, end, "mode", mode, sizeof(mode));
            (void)CJ_GetStringMember(assignment, end, "ruleset", ruleset, sizeof(ruleset));
            (void)CJ_GetStringMember(assignment, end, "ticket", joinTicket, sizeof(joinTicket));
            (void)CJ_GetStringMember(assignment, end, "address", address, sizeof(address));
            if (address[0] && !CL_CentralServerAddressValid(address)) {
                address[0] = '\0';
            }
        }
        if (!matchId[0] && queueId[0]) {
            Q_strncpyz(matchId, queueId, sizeof(matchId));
        }
        if (!serverId[0]) {
            Q_strncpyz(status, "matched: awaiting assignment", sizeof(status));
            changed = CL_CentralSetStatusChanged(status);
            if (verbose || changed) {
                Com_Printf("central: state=matched but no assignment server yet\n");
            }
            return;
        }
        if (!address[0]) {
            if (!CL_CentralResolveServer(serverId, address, sizeof(address))) {
                Com_sprintf(status, sizeof(status), "matched: locating server %s", serverId);
                changed = CL_CentralSetStatusChanged(status);
                if (verbose || changed) {
                    Com_Printf("central: state=matched server=%s (address lookup pending)\n", serverId);
                }
                if (!centralPolling) {
                    CL_CentralStartPollState();
                }
                return;
            }
        }
        Com_sprintf(status, sizeof(status), "matched: connecting %s", address);
        CL_CentralSetStatus(status);
        Com_Printf("central: MATCH FOUND mode=%s ruleset=%s map=%s server=%s match=%s assignment=%s ticket=%s\n",
                   mode[0] ? mode : "?", ruleset[0] ? ruleset : "?", mapName[0] ? mapName : "?",
                   serverId, matchId[0] ? matchId : "?", assignmentId[0] ? assignmentId : "?",
                   joinTicket[0] ? "received" : "missing");
        Com_Printf("central: connecting to %s\n", address);
        CL_CentralCancelPollState(qtrue);
        Cbuf_AddText(va("connect %s\n", address));
        return;
    }

    if (!strcmp(state, "timeout") || !strcmp(state, "cancelled") || !strcmp(state, "left") || !strcmp(state, "idle")) {
        const char* oldTicket = Cvar_VariableString("cl_centralTicket");
        qboolean hadTicket = (qboolean)(oldTicket && oldTicket[0]);

        CL_CentralCancelPollState(qtrue);
        changed = CL_CentralSetStatusChanged(state);
        if (verbose || changed || hadTicket) {
            Com_Printf("central: queue %s; ticket cleared\n", state);
        }
        return;
    }

    Com_sprintf(status, sizeof(status), "%s", state);
    changed = CL_CentralSetStatusChanged(status);
    if (verbose || changed) {
        Com_Printf("central: state=%s ticket=%s\n", state, Cvar_VariableString("cl_centralTicket"));
    }
}

/*
=============================================================================
Commands
=============================================================================
*/

static void CL_CentralQueue_f(void) {
    const char* url = Cvar_VariableString("cl_centralUrl");
    const char* token;
    char mode[64], ruleset[64], region[32], ticket[256], state[64], outlet[512], stateEsc[128];
    char esc[512];
    char body[CENTRAL_BODY_MAX];
    const char* pingSamples;
    int code = 0;
    const char* end;
    const char* argMode;
    const char* argRuleset;
    char steamId[64];

    if (Cmd_Argc() < 2) {
        Com_Printf("usage: central_queue <mode> <ql|qc>\n");
        return;
    }
    if (!CL_CentralUrlValid(url)) {
        Com_Printf("central_queue: invalid cl_centralUrl '%s'\n", url ? url : "");
        CL_CentralSetStatus("error: invalid url");
        return;
    }
    argMode = Cmd_Argv(1);
    argRuleset = (Cmd_Argc() >= 3 && Cmd_Argv(2)[0]) ? Cmd_Argv(2) : "ql";
    if (!CL_CentralSanitizeToken(argMode, mode, sizeof(mode))) {
        Com_Printf("central_queue: invalid mode '%s'\n", argMode);
        return;
    }
    if (!CL_CentralSanitizeToken(argRuleset, ruleset, sizeof(ruleset))) {
        Com_Printf("central_queue: invalid ruleset '%s'\n", argRuleset);
        return;
    }
    if (CL_CentralEscape(mode, esc, sizeof(esc)) < 0 || CL_CentralEscape(ruleset, stateEsc, sizeof(stateEsc)) < 0) {
        Com_Printf("central_queue: mode/ruleset too long\n");
        return;
    }
    if (!CL_CentralEnsureAuth("central_queue", qtrue)) {
        return;
    }
    token = CL_CentralToken();
    CL_CentralSteamId(steamId, sizeof(steamId));
    (void)CL_CentralSanitizeToken(Cvar_VariableString("cl_centralRegion"), region, sizeof(region));
    if (!region[0]) {
        Q_strncpyz(region, "eu", sizeof(region));
    }
    if (CL_CentralEscape(region, outlet, sizeof(outlet)) < 0) {
        Q_strncpyz(outlet, "eu", sizeof(outlet));
    }
    pingSamples = Cvar_VariableString("cl_centralPingSamples");
    if (!pingSamples || pingSamples[0] != '{') {
        pingSamples = "{}";
    }
    Com_sprintf(body, sizeof(body),
                "{\"mode\":\"%s\",\"ruleset\":\"%s\",\"ranked\":true,\"party\":[\"%s\"],\"regions\":[\"%s\"],"
                "\"ping_samples\":%s}",
                esc, stateEsc, steamId, outlet, pingSamples);
    if (!CL_CentralRequest(url, "/api/v1/queue/join", "POST", body, token, centralRespBody, sizeof(centralRespBody),
                           &code)) {
        Com_Printf("central_queue: request failed (server unreachable or timeout)\n");
        CL_CentralSetStatus("error: offline");
        return;
    }
    if (code < 200 || code >= 300) {
        char err[160];

        (void)CL_CentralErrorText(centralRespBody, err, sizeof(err));
        Com_Printf("central_queue: HTTP %i %s\n", code, err);
        CL_CentralSetStatus("error: queue join failed");
        if (code == 401) {
            Cvar_Set("cl_centralToken", "");
        }
        return;
    }
    end = centralRespBody + strlen(centralRespBody);
    ticket[0] = '\0';
    state[0] = '\0';
    if (!CJ_GetStringMember(centralRespBody, end, "queue_id", ticket, sizeof(ticket)) || !ticket[0]) {
        Com_Printf("central_queue: response did not contain a queue_id\n");
        CL_CentralSetStatus("error: queue response");
        return;
    }
    (void)CJ_GetStringMember(centralRespBody, end, "state", state, sizeof(state));
    CL_CentralSetTicket(ticket);
    CL_CentralStartPollState();
    Com_Printf("central_queue: joined mode=%s ruleset=%s ticket=%s state=%s\n", mode, ruleset, ticket,
               state[0] ? state : "waiting");
    CL_CentralProcessStatus(centralRespBody, qfalse);
}

static void CL_CentralCancel_f(void) {
    const char* url = Cvar_VariableString("cl_centralUrl");
    const char* token;
    char ticket[CENTRAL_TICKET_MAX], ticketEsc[1024];
    char body[CENTRAL_BODY_MAX], state[64] = "";
    int code = 0;
    const char* end;

    if (!CL_CentralUrlValid(url)) {
        Com_Printf("central_cancel: invalid cl_centralUrl\n");
        return;
    }
    if (!CL_CentralEnsureAuth("central_cancel", qtrue)) {
        CL_CentralCancelPollState(qtrue);
        CL_CentralSetStatus("cancelled");
        return;
    }
    token = CL_CentralToken();
    Q_strncpyz(ticket, Cvar_VariableString("cl_centralTicket"), sizeof(ticket));
    if (ticket[0]) {
        if (CL_CentralEscape(ticket, ticketEsc, sizeof(ticketEsc)) < 0) {
            Com_Printf("central_cancel: ticket too long\n");
            return;
        }
        Com_sprintf(body, sizeof(body), "{\"queue_id\":\"%s\"}", ticketEsc);
    } else {
        Q_strncpyz(body, "{}", sizeof(body));
    }
    if (!CL_CentralRequest(url, "/api/v1/queue/leave", "POST", body, token, centralRespBody, sizeof(centralRespBody),
                           &code)) {
        Com_Printf("central_cancel: request failed (server unreachable or timeout)\n");
        CL_CentralSetStatus("error: offline (cancel failed)");
        return;
    }
    if (code == 404) {
        Com_Printf("central_cancel: queue entry no longer exists; clearing local ticket\n");
        CL_CentralCancelPollState(qtrue);
        CL_CentralSetStatus("left");
        return;
    }
    if (code < 200 || code >= 300) {
        char err[160];

        (void)CL_CentralErrorText(centralRespBody, err, sizeof(err));
        Com_Printf("central_cancel: HTTP %i %s\n", code, err);
        CL_CentralSetStatus("error: cancel failed");
        if (code == 401) {
            Cvar_Set("cl_centralToken", "");
        }
        return;
    }
    end = centralRespBody + strlen(centralRespBody);
    (void)CJ_GetStringMember(centralRespBody, end, "state", state, sizeof(state));
    CL_CentralCancelPollState(qtrue);
    CL_CentralSetStatus("cancelled");
    Com_Printf("central_cancel: left queue (state=%s)\n", state[0] ? state : "left");
}

static void CL_CentralStatus_f(void) {
    const char* url = Cvar_VariableString("cl_centralUrl");
    const char* token;
    int code = 0;

    if (!CL_CentralUrlValid(url)) {
        Com_Printf("central_status: invalid cl_centralUrl\n");
        return;
    }
    if (!CL_CentralEnsureAuth("central_status", qtrue)) {
        return;
    }
    token = CL_CentralToken();
    if (!CL_CentralRequest(url, "/api/v1/queue/status", "GET", NULL, token, centralRespBody, sizeof(centralRespBody),
                           &code)) {
        Com_Printf("central_status: request failed (server unreachable or timeout); ticket kept=%s\n",
                   Cvar_VariableString("cl_centralTicket"));
        if (CL_CentralSetStatusChanged("error: offline")) {
            /* status transition is enough */
        }
        return;
    }
    if (code == 401 || code == 403) {
        char err[160];

        (void)CL_CentralErrorText(centralRespBody, err, sizeof(err));
        Com_Printf("central_status: HTTP %i %s (run central_auth again)\n", code, err);
        Cvar_Set("cl_centralToken", "");
        CL_CentralSetStatus("error: auth expired");
        return;
    }
    if (code < 200 || code >= 300) {
        char err[160];

        (void)CL_CentralErrorText(centralRespBody, err, sizeof(err));
        Com_Printf("central_status: HTTP %i %s\n", code, err);
        CL_CentralSetStatus("error: status failed");
        return;
    }
    Com_Printf("central_status: url=%s ticket=%s\n", url, Cvar_VariableString("cl_centralTicket"));
    CL_CentralProcessStatus(centralRespBody, qtrue);
}

/*
=============================================================================
Attestation hashing (SHA-256, streaming, self-contained)
=============================================================================
*/

typedef struct {
    unsigned int h[8];
    unsigned long long bits;
    byte block[64];
    int used;
} centralSha_t;

static const unsigned int centralShaK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

#define CENTRAL_ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void CL_CentralShaInit(centralSha_t* s) {
    static const unsigned int init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                         0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

    Com_Memcpy(s->h, init, sizeof(init));
    s->bits = 0;
    s->used = 0;
}

static void CL_CentralShaBlock(centralSha_t* s, const byte* p) {
    unsigned int w[64], v[8], t1, t2;
    int i;

    for (i = 0; i < 16; i++) {
        w[i] = ((unsigned int)p[i * 4] << 24) | ((unsigned int)p[i * 4 + 1] << 16) |
               ((unsigned int)p[i * 4 + 2] << 8) | (unsigned int)p[i * 4 + 3];
    }
    for (i = 16; i < 64; i++) {
        w[i] = w[i - 16] + (CENTRAL_ROR(w[i - 15], 7) ^ CENTRAL_ROR(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 7] +
               (CENTRAL_ROR(w[i - 2], 17) ^ CENTRAL_ROR(w[i - 2], 19) ^ (w[i - 2] >> 10));
    }
    Com_Memcpy(v, s->h, sizeof(v));
    for (i = 0; i < 64; i++) {
        t1 = v[7] + (CENTRAL_ROR(v[4], 6) ^ CENTRAL_ROR(v[4], 11) ^ CENTRAL_ROR(v[4], 25)) +
             ((v[4] & v[5]) ^ (~v[4] & v[6])) + centralShaK[i] + w[i];
        t2 = (CENTRAL_ROR(v[0], 2) ^ CENTRAL_ROR(v[0], 13) ^ CENTRAL_ROR(v[0], 22)) +
             ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        v[7] = v[6];
        v[6] = v[5];
        v[5] = v[4];
        v[4] = v[3] + t1;
        v[3] = v[2];
        v[2] = v[1];
        v[1] = v[0];
        v[0] = t1 + t2;
    }
    for (i = 0; i < 8; i++) {
        s->h[i] += v[i];
    }
}

static void CL_CentralShaUpdate(centralSha_t* s, const void* data, int len) {
    const byte* p = (const byte*)data;

    s->bits += (unsigned long long)len * 8;
    while (len > 0) {
        int n = 64 - s->used < len ? 64 - s->used : len;

        Com_Memcpy(s->block + s->used, p, n);
        s->used += n;
        p += n;
        len -= n;
        if (s->used == 64) {
            CL_CentralShaBlock(s, s->block);
            s->used = 0;
        }
    }
}

static void CL_CentralShaHex(centralSha_t* s, char* out) {
    unsigned long long bits = s->bits;
    byte pad = 0x80;
    byte len[8];
    int i;

    CL_CentralShaUpdate(s, &pad, 1);
    pad = 0;
    while (s->used != 56) {
        CL_CentralShaUpdate(s, &pad, 1);
    }
    for (i = 0; i < 8; i++) {
        len[i] = (byte)(bits >> (56 - i * 8));
    }
    CL_CentralShaUpdate(s, len, 8);
    for (i = 0; i < 8; i++) {
        Com_sprintf(out + i * 8, 9, "%08x", s->h[i]);
    }
    out[64] = '\0';
}

static void CL_CentralHashString(const char* text, char out[65]) {
    centralSha_t sha;

    CL_CentralShaInit(&sha);
    CL_CentralShaUpdate(&sha, text ? text : "", (int)strlen(text ? text : ""));
    CL_CentralShaHex(&sha, out);
}

static qboolean CL_CentralHashFile(const char* path, char out[65], qboolean sampleLarge) {
    static byte buf[16384];
    centralSha_t sha;
    FILE* f;
    long long total = 0;
    int n;

    if (!path || !path[0]) {
        return qfalse;
    }
    f = Sys_FOpen(path, "rb");
    if (!f) {
        return qfalse;
    }
    CL_CentralShaInit(&sha);
    while ((n = (int)fread(buf, 1, sizeof(buf), f)) > 0) {
        CL_CentralShaUpdate(&sha, buf, n);
        total += n;
        if (sampleLarge && total >= CENTRAL_HASH_SAMPLE) {
            break;
        }
    }
    fclose(f);
    if (total <= 0) {
        return qfalse;
    }
    CL_CentralShaHex(&sha, out);
    return qtrue;
}

static qboolean CL_CentralFileExists(const char* path) {
    FILE* f;

    if (!path || !path[0]) {
        return qfalse;
    }
    f = Sys_FOpen(path, "rb");
    if (f) {
        fclose(f);
        return qtrue;
    }
    return qfalse;
}

static qboolean CL_CentralLookupFile(const char* name, char* out, int outSize) {
    const char* bases[3];
    char path[MAX_OSPATH];
    int i;

    if (!out || outSize <= 0) {
        return qfalse;
    }
    out[0] = '\0';
    bases[0] = Cvar_VariableString("fs_basepath");
    bases[1] = Cvar_VariableString("fs_homepath");
    bases[2] = Sys_DefaultInstallPath();
    for (i = 0; i < 3; i++) {
        if (!bases[i] || !bases[i][0]) {
            continue;
        }
        Q_strncpyz(path, FS_BuildOSPath(bases[i], BASEGAME_DIR, name), sizeof(path));
        if (CL_CentralFileExists(path)) {
            Q_strncpyz(out, path, outSize);
            return qtrue;
        }
        Q_strncpyz(path, FS_BuildOSPath(bases[i], BASEGAME_DIR_RETAIL, name), sizeof(path));
        if (CL_CentralFileExists(path)) {
            Q_strncpyz(out, path, outSize);
            return qtrue;
        }
    }
    return qfalse;
}

static qboolean CL_CentralFindExe(char* out, int outSize) {
    char path[MAX_OSPATH];
    const char* dir = Sys_BinaryPath();
    const char* name = Sys_BinaryName();

    if (!out || outSize <= 0) {
        return qfalse;
    }
    out[0] = '\0';
    if (name && name[0]) {
        if (dir && dir[0] && !strchr(name, '/') && !strchr(name, '\\')) {
            Com_sprintf(path, sizeof(path), "%s%c%s", dir, PATH_SEP, name);
        } else {
            Q_strncpyz(path, name, sizeof(path));
        }
        if (CL_CentralFileExists(path)) {
            Q_strncpyz(out, path, outSize);
            return qtrue;
        }
    }
    if (dir && dir[0] && CL_CentralFileExists(dir)) {
        Q_strncpyz(out, dir, outSize);
        return qtrue;
    }
    return qfalse;
}

static qboolean CL_CentralHashFirstLookup(const char* const* names, int numNames, char out[65], qboolean sampleLarge,
                                         char* usedPath, int usedPathSize) {
    char path[MAX_OSPATH];
    int i;

    for (i = 0; i < numNames; i++) {
        if (CL_CentralLookupFile(names[i], path, sizeof(path)) && CL_CentralHashFile(path, out, sampleLarge)) {
            if (usedPath && usedPathSize > 0) {
                Q_strncpyz(usedPath, path, usedPathSize);
            }
            return qtrue;
        }
    }
    return qfalse;
}

static void CL_CentralAttest_f(void) {
    static const char* const cgameNames[] = {
        "cgame.x86_64.dll", "cgame.x86.dll", "cgame.dll", "cgame.x86_64.so",
        "cgame.so",         "cgame.x86_64.dylib", "cgame.dylib", "cgame.qvm"};
    static const char* const uiNames[] = {
        "ui.x86_64.dll", "ui.x86.dll", "ui.dll", "ui.x86_64.so",
        "ui.so",         "ui.x86_64.dylib", "ui.dylib", "ui.qvm"};
    static const char* const pakNames[] = {"pak00.pk3", "pak01.pk3"};
    static const char* const manifestNames[] = {"qzbin.pk3", "manifest.json"};

    const char* url = Cvar_VariableString("cl_centralUrl");
    const char* token;
    char steamId[64];
    char exe[65], cgame[65], ui[65], paks[65], manifest[65];
    char path[MAX_OSPATH];
    char body[CENTRAL_BODY_MAX];
    char resp[CENTRAL_RESP_MAX];
    char outToken[1024], digest[128], reason[64], expires[64] = "";
    char versionKey[160];
    int code = 0;
    const char* end;
    const char* v;

    if (!CL_CentralUrlValid(url)) {
        Com_Printf("central_attest: invalid cl_centralUrl\n");
        return;
    }
    if (!CL_CentralEnsureAuth("central_attest", qtrue)) {
        return;
    }
    token = CL_CentralToken();
    CL_CentralSteamId(steamId, sizeof(steamId));

    Com_sprintf(versionKey, sizeof(versionKey), "%s|%s|%s", PRODUCT_VERSION, Cvar_VariableString("qz_build"),
                Cvar_VariableString("qz"));

    if (CL_CentralFindExe(path, sizeof(path)) && CL_CentralHashFile(path, exe, qfalse)) {
        Com_Printf("central_attest: exe=%s\n", path);
    } else {
        CL_CentralHashString(va("%s|exe", versionKey), exe);
        Com_Printf("central_attest: warning: executable not found, using version fallback hash\n");
    }
    if (CL_CentralHashFirstLookup(cgameNames, (int)ARRAY_LEN(cgameNames), cgame, qfalse, path, sizeof(path))) {
        Com_Printf("central_attest: cgame=%s\n", path);
    } else {
        CL_CentralHashString(va("%s|cgame", versionKey), cgame);
        Com_Printf("central_attest: warning: cgame binary not found, using version fallback hash\n");
    }
    if (CL_CentralHashFirstLookup(uiNames, (int)ARRAY_LEN(uiNames), ui, qfalse, path, sizeof(path))) {
        Com_Printf("central_attest: ui=%s\n", path);
    } else {
        CL_CentralHashString(va("%s|ui", versionKey), ui);
        Com_Printf("central_attest: warning: ui binary not found, using version fallback hash\n");
    }
    if (CL_CentralHashFirstLookup(pakNames, (int)ARRAY_LEN(pakNames), paks, qtrue, path, sizeof(path))) {
        Com_Printf("central_attest: paks=%s (sha256 of up to 4MiB sample)\n", path);
    } else {
        CL_CentralHashString(va("%s|paks", versionKey), paks);
        Com_Printf("central_attest: warning: pak00/pak01 not found, using version fallback hash\n");
    }
    if (CL_CentralHashFirstLookup(manifestNames, (int)ARRAY_LEN(manifestNames), manifest, qtrue, path, sizeof(path))) {
        Com_Printf("central_attest: manifest=%s\n", path);
    } else {
        CL_CentralHashString(va("%s|manifest", versionKey), manifest);
        Com_Printf("central_attest: warning: qzbin.pk3/manifest.json not found, using version fallback hash\n");
    }

    Com_sprintf(body, sizeof(body),
                "{\"steamid\":\"%s\",\"build\":{\"exe\":\"%s\",\"cgame\":\"%s\",\"ui\":\"%s\",\"paks\":\"%s\","
                "\"manifest\":\"%s\"}}",
                steamId, exe, cgame, ui, paks, manifest);
    if (!CL_CentralRequest(url, "/api/v1/attest/client", "POST", body, token, resp, sizeof(resp), &code)) {
        Com_Printf("central_attest: request failed (server unreachable or timeout)\n");
        CL_CentralSetStatus("error: offline");
        return;
    }
    if (code < 200 || code >= 300) {
        char err[160];

        (void)CL_CentralErrorText(resp, err, sizeof(err));
        Com_Printf("central_attest: HTTP %i %s\n", code, err);
        if (code == 403) {
            CL_CentralSetStatus("error: build not allowed");
        } else if (code == 401) {
            Com_Printf("central_attest: session token rejected; clearing token (run central_auth)\n");
            Cvar_Set("cl_centralToken", "");
            CL_CentralSetStatus("error: auth expired");
        } else {
            CL_CentralSetStatus("error: attest failed");
        }
        return;
    }
    end = resp + strlen(resp);
    if (!CJ_GetStringMember(resp, end, "token", outToken, sizeof(outToken)) || !outToken[0]) {
        Com_Printf("central_attest: response did not contain an attestation token\n");
        CL_CentralSetStatus("error: attest response");
        return;
    }
    digest[0] = '\0';
    reason[0] = '\0';
    (void)CJ_GetStringMember(resp, end, "build_digest", digest, sizeof(digest));
    (void)CJ_GetStringMember(resp, end, "reason", reason, sizeof(reason));
    v = CJ_ObjectGet(resp, end, "expires_in");
    if (v && v < end) {
        char tmp[64];

        if (CJ_ValueText(v, end, tmp, sizeof(tmp))) {
            Q_strncpyz(expires, tmp, sizeof(expires));
        }
    }
    Cvar_Set("cl_centralAttestToken", outToken);
    Cvar_Set("cl_centralBuildDigest", digest);
    CL_CentralSetStatus("attested");
    Com_Printf("central_attest: build accepted digest=%s reason=%s%s%s%s token stored in cl_centralAttestToken\n",
               digest[0] ? digest : "?", reason[0] ? reason : "?", expires[0] ? " expires_in=" : "",
               expires[0] ? expires : "", expires[0] ? "s" : "");
}

/*
=============================================================================
Init / frame / shutdown
=============================================================================
*/

qboolean CL_CentralIsEnabled(void) { return (qboolean)(cl_centralEnable && cl_centralEnable->integer); }

static void CL_TwitchInit(void);
static void CL_TwitchFrame(void);
static void CL_TwitchShutdown(void);

void CL_CentralInit(void) {
    cl_centralEnable = Cvar_Get("cl_centralEnable", "0", CVAR_ARCHIVE | CVAR_USERSAVE);
    cl_centralUrl = Cvar_Get("cl_centralUrl", CENTRAL_DEFAULT_URL, CVAR_ARCHIVE | CVAR_USERSAVE);
    cl_centralToken = Cvar_Get("cl_centralToken", "", CVAR_ARCHIVE);
    cl_centralDevAuth = Cvar_Get("cl_centralDevAuth", "1", CVAR_ARCHIVE | CVAR_USERSAVE);
    cl_centralPollMs = Cvar_Get("cl_centralPollMs", "1000", CVAR_ARCHIVE | CVAR_USERSAVE);
    Cvar_CheckRange(cl_centralPollMs, 200, 60000, qtrue);
    cl_centralRegion = Cvar_Get("cl_centralRegion", "eu", CVAR_ARCHIVE | CVAR_USERSAVE);
    cl_centralPingSamples = Cvar_Get("cl_centralPingSamples", "{}", CVAR_ARCHIVE);
    cl_centralSteamTicket = Cvar_Get("cl_centralSteamTicket", "", CVAR_TEMP);
    Cvar_Get("cl_centraSteamTicket", "", CVAR_TEMP);
    cl_centralTicket = Cvar_Get("cl_centralTicket", "", CVAR_ROM);
    cl_centralStatus = Cvar_Get("cl_centralStatus", "", CVAR_ROM);
    cl_centralAttestToken = Cvar_Get("cl_centralAttestToken", "", CVAR_ROM);
    cl_centralBuildDigest = Cvar_Get("cl_centralBuildDigest", "", CVAR_ROM);
    Cvar_SetDescription(cl_centralEnable,
                        "Enable central-server matchmaking integration (0=local mock ranked queue, 1=central backend).");
    Cvar_SetDescription(cl_centralUrl, "Central backend base URL (http:// local dev or https:// production).");
    Cvar_SetDescription(cl_centralToken, "Bearer session token obtained by central_auth.");
    Cvar_SetDescription(cl_centralDevAuth, "Use POST /api/v1/auth/dev in central_auth/central_queue when dev mode.");
    Cvar_SetDescription(cl_centralPollMs, "Queue status polling interval in milliseconds (200..60000).");
    Cvar_SetDescription(cl_centralRegion, "Preferred region sent to central queue join (default eu).");
    Cvar_SetDescription(cl_centralPingSamples, "JSON object of ping samples {server_id:rtt_ms} sent on queue join.");
    Cvar_SetDescription(cl_centralSteamTicket, "Steam auth ticket hex/string for central_auth when cl_centralDevAuth=0.");

    Cmd_AddCommand("central_auth", CL_CentralAuth_f);
    Cmd_AddCommand("central_queue", CL_CentralQueue_f);
    Cmd_AddCommand("central_cancel", CL_CentralCancel_f);
    Cmd_AddCommand("central_status", CL_CentralStatus_f);
    Cmd_AddCommand("central_attest", CL_CentralAttest_f);

    if (!centralShared.mutex) {
        centralShared.mutex = Sys_MutexCreate();
    }
    CL_CentralLock();
    centralShared.running = qtrue;
    centralShared.active = qfalse;
    centralShared.pollRequested = qfalse;
    centralShared.requestInFlight = qfalse;
    centralShared.resultPending = qfalse;
    centralShared.generation = centralPollGeneration;
    if (!centralShared.url[0]) {
        Q_strncpyz(centralShared.url, CENTRAL_DEFAULT_URL, sizeof(centralShared.url));
    }
    CL_CentralUnlock();
    if (!centralThreadStarted && centralShared.mutex) {
        void* handle = Sys_ThreadCreate(CL_CentralPollThread, NULL);

        centralThreadStarted = (handle != NULL) ? qtrue : qfalse;
    }
    if (!centralThreadStarted) {
        Com_Printf("central: worker thread unavailable, queue polling will run on the main thread\n");
    }
    /* Resume polling a queue ticket that survived a client restart, if still authenticated. */
    if (Cvar_VariableString("cl_centralTicket")[0] && CL_CentralToken()[0]) {
        centralPolling = qtrue;
        centralLastPollMs = cls.realtime;
    }
    CL_TwitchInit();
}

void CL_CentralFrame(void) {
    const char* token;
    const char* ticket;
    const char* url;
    int interval;
    qboolean haveResult = qfalse, resultNetOk = qfalse;
    int resultStatus = 0;

    CL_TwitchFrame();
    if (!cl_centralEnable) {
        return;
    }
    if (!cl_centralEnable->integer) {
        CL_CentralLock();
        centralShared.active = qfalse;
        centralShared.pollRequested = qfalse;
        CL_CentralUnlock();
        return;
    }
    url = Cvar_VariableString("cl_centralUrl");
    token = CL_CentralToken();
    ticket = Cvar_VariableString("cl_centralTicket");
    if (!ticket) {
        ticket = "";
    }
    interval = cl_centralPollMs ? cl_centralPollMs->integer : 1000;
    if (interval < 200) {
        interval = 200;
    }
    if (interval > 60000) {
        interval = 60000;
    }
    CL_CentralLock();
    centralShared.active = qtrue;
    centralShared.url[0] = '\0';
    if (url && url[0]) {
        Q_strncpyz(centralShared.url, url, sizeof(centralShared.url));
    }
    Q_strncpyz(centralShared.token, token, sizeof(centralShared.token));
    Q_strncpyz(centralShared.ticket, ticket, sizeof(centralShared.ticket));
    if (centralShared.resultPending && centralShared.resultGeneration == centralPollGeneration) {
        resultNetOk = centralShared.resultNetOk;
        resultStatus = centralShared.resultHttpStatus;
        if (centralShared.resultNetOk) {
            Q_strncpyz(centralPollBody, centralShared.resultBody, sizeof(centralPollBody));
        }
        centralShared.resultPending = qfalse;
        haveResult = qtrue;
    } else if (centralShared.resultPending) {
        centralShared.resultPending = qfalse;
    }
    CL_CentralUnlock();

    if (haveResult) {
        if (!resultNetOk) {
            qboolean changed = CL_CentralSetStatusChanged("offline (retrying)");
            if (changed || centralLastErrorLogMs == 0 ||
                (cls.realtime - centralLastErrorLogMs) >= CENTRAL_ERROR_LOG_MS) {
                centralLastErrorLogMs = cls.realtime;
                Com_Printf("central: status poll failed (server unreachable/timeout); ticket kept, retrying\n");
            }
        } else if (resultStatus >= 200 && resultStatus < 300) {
            CL_CentralProcessStatus(centralPollBody, qfalse);
        } else if (resultStatus == 401 || resultStatus == 403) {
            char err[160];

            (void)CL_CentralErrorText(centralPollBody, err, sizeof(err));
            if (CL_CentralSetStatusChanged("error: auth expired")) {
                Com_Printf("central: status poll HTTP %i %s; run central_auth again\n", resultStatus, err);
            }
            Cvar_Set("cl_centralToken", "");
            centralPolling = qfalse;
        } else {
            if (CL_CentralSetStatusChanged("error: server")) {
                Com_Printf("central: status poll HTTP %i; ticket kept, retrying\n", resultStatus);
            }
        }
    }

    ticket = Cvar_VariableString("cl_centralTicket");
    token = CL_CentralToken();
    if (!centralPolling || !ticket || !ticket[0] || !token || !token[0]) {
        CL_CentralLock();
        if (!centralPolling || !ticket || !ticket[0] || !token || !token[0]) {
            centralShared.pollRequested = qfalse;
        }
        CL_CentralUnlock();
        return;
    }
    if ((cls.realtime - centralLastPollMs) < interval) {
        return;
    }
    centralLastPollMs = cls.realtime;
    if (centralThreadStarted) {
        CL_CentralLock();
        if (!centralShared.requestInFlight && !centralShared.resultPending) {
            centralShared.pollRequested = qtrue;
        }
        CL_CentralUnlock();
    } else if (CL_CentralUrlValid(url)) {
        int code = 0;

        if (!CL_CentralRequest(url, "/api/v1/queue/status", "GET", NULL, token, centralRespBody, sizeof(centralRespBody),
                               &code)) {
            qboolean changed = CL_CentralSetStatusChanged("offline (retrying)");
            if (changed || centralLastErrorLogMs == 0 ||
                (cls.realtime - centralLastErrorLogMs) >= CENTRAL_ERROR_LOG_MS) {
                centralLastErrorLogMs = cls.realtime;
                Com_Printf("central: status poll failed (server unreachable/timeout); ticket kept, retrying\n");
            }
        } else if (code >= 200 && code < 300) {
            CL_CentralProcessStatus(centralRespBody, qfalse);
        }
    }
}

void CL_CentralShutdown(void) {
    CL_CentralLock();
    centralShared.active = qfalse;
    centralShared.pollRequested = qfalse;
    centralShared.resultPending = qfalse;
    centralShared.generation = ++centralPollGeneration;
    CL_CentralUnlock();
    centralPolling = qfalse;
    Cmd_RemoveCommand("central_auth");
    Cmd_RemoveCommand("central_queue");
    Cmd_RemoveCommand("central_cancel");
    Cmd_RemoveCommand("central_status");
    Cmd_RemoveCommand("central_attest");
    CL_TwitchShutdown();
}

/*
=============================================================================
Twitch channel chat (local-only overlay, IRC over WinHTTP WebSocket)
=============================================================================
*/

#define TWITCH_MAX_QUEUE 64
#define TWITCH_CHANNEL_MAX 32
#define TWITCH_NICK_MAX 64
#define TWITCH_TEXT_MAX 400

typedef struct {
    char nick[TWITCH_NICK_MAX];
    char text[TWITCH_TEXT_MAX];
} twitchMsg_t;

static cvar_t* cl_twitchChannel;
static cvar_t* cl_twitchStatus;

static struct {
    void* mutex;
    qboolean running;
    qboolean threadStarted;
    int generation;
    char desired[TWITCH_CHANNEL_MAX];
    char workerStatus[64];
    twitchMsg_t queue[TWITCH_MAX_QUEUE];
    int head;
    int tail;
    int count;
} twitchShared;

static char twitchLastChannel[TWITCH_CHANNEL_MAX];
static char twitchLastStatus[64];

static void CL_TwitchNormalizeChannel(const char* in, char* out, int outSize) {
    const char *p, *start, *tv;
    int i, n = 0;

    if (!out || outSize <= 0) {
        return;
    }
    out[0] = '\0';
    if (!in) {
        return;
    }
    p = in;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    tv = Q_stristr(p, "twitch.tv/");
    if (tv) {
        p = tv + 10;
    } else if (*p == '#') {
        p++;
    }
    if (!Q_stricmpn(p, "popout/", 7)) {
        p += 7;
    } else if (!Q_stricmpn(p, "embed/", 6)) {
        p += 6;
    }
    while (*p == '/') {
        p++;
    }
    start = p;
    while (*p && *p != '/' && *p != '?' && *p != '#' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        p++;
    }
    n = (int)(p - start);
    if (n <= 0) {
        return;
    }
    if (n >= TWITCH_CHANNEL_MAX) {
        n = TWITCH_CHANNEL_MAX - 1;
    }
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)start[i];

        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - 'A' + 'a');
        }
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
            out[0] = '\0';
            return;
        }
        out[i] = (char)c;
    }
    out[n] = '\0';
    if (outSize <= n) {
        out[outSize - 1] = '\0';
    }
}

static void CL_TwitchSetWorkerStatus(const char* status) {
    if (!twitchShared.mutex) {
        return;
    }
    Sys_MutexLock(twitchShared.mutex);
    Q_strncpyz(twitchShared.workerStatus, status ? status : "", sizeof(twitchShared.workerStatus));
    Sys_MutexUnlock(twitchShared.mutex);
}

static void CL_TwitchQueueMessage(const char* nick, const char* text) {
    twitchMsg_t msg;

    if (!nick || !text || !text[0] || !twitchShared.mutex) {
        return;
    }
    memset(&msg, 0, sizeof(msg));
    Q_strncpyz(msg.nick, nick, sizeof(msg.nick));
    Q_strncpyz(msg.text, text, sizeof(msg.text));
    Sys_MutexLock(twitchShared.mutex);
    if (twitchShared.count >= TWITCH_MAX_QUEUE) {
        twitchShared.head = (twitchShared.head + 1) % TWITCH_MAX_QUEUE;
        twitchShared.count--;
    }
    twitchShared.queue[twitchShared.tail] = msg;
    twitchShared.tail = (twitchShared.tail + 1) % TWITCH_MAX_QUEUE;
    twitchShared.count++;
    Sys_MutexUnlock(twitchShared.mutex);
}

#ifdef _WIN32
static qboolean CL_TwitchSend(HINTERNET ws, const char* text) {
    if (!ws || !text) {
        return qfalse;
    }
    return (WinHttpWebSocketSend(ws, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, (PVOID)text,
                                 (DWORD)strlen(text)) == ERROR_SUCCESS) ? qtrue : qfalse;
}

static void CL_TwitchCloseHandles(HINTERNET* session, HINTERNET* connect, HINTERNET* ws) {
    if (ws && *ws) {
        WinHttpWebSocketClose(*ws, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, NULL, 0);
        WinHttpCloseHandle(*ws);
        *ws = NULL;
    }
    if (connect && *connect) {
        WinHttpCloseHandle(*connect);
        *connect = NULL;
    }
    if (session && *session) {
        WinHttpCloseHandle(*session);
        *session = NULL;
    }
}

static qboolean CL_TwitchWssOpen(const char* channel, HINTERNET* sessionOut, HINTERNET* connectOut,
                                 HINTERNET* wsOut) {
    HINTERNET session = NULL, connect = NULL, request = NULL, ws = NULL;
    char nick[32], line[128], join[128];
    unsigned int id;

    session = WinHttpOpen(L"ironveil-twitch/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                          WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        return qfalse;
    }
    WinHttpSetTimeouts(session, 5000, 5000, 5000, 1000);
    connect = WinHttpConnect(session, L"irc-ws.chat.twitch.tv", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connect) {
        CL_TwitchCloseHandles(&session, &connect, &ws);
        return qfalse;
    }
    request = WinHttpOpenRequest(connect, L"GET", L"/", NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 WINHTTP_FLAG_SECURE);
    if (!request || !WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, NULL, 0) ||
        !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, NULL)) {
        if (request) {
            WinHttpCloseHandle(request);
        }
        CL_TwitchCloseHandles(&session, &connect, &ws);
        return qfalse;
    }
    ws = WinHttpWebSocketCompleteUpgrade(request, 0);
    WinHttpCloseHandle(request);
    if (!ws) {
        CL_TwitchCloseHandles(&session, &connect, &ws);
        return qfalse;
    }
    id = (unsigned int)Sys_Milliseconds();
    Com_sprintf(nick, sizeof(nick), "justinfan%05u", 10000u + (id % 90000u));
    Com_sprintf(line, sizeof(line), "NICK %s\r\n", nick);
    Com_sprintf(join, sizeof(join), "JOIN #%s\r\n", channel);
    /* Twitch parses one IRC command per WebSocket frame. */
    if (!CL_TwitchSend(ws, "CAP REQ :twitch.tv/tags twitch.tv/commands\r\n") ||
        !CL_TwitchSend(ws, "PASS SCHMOOPIIE\r\n") ||
        !CL_TwitchSend(ws, line) ||
        !CL_TwitchSend(ws, join)) {
        CL_TwitchCloseHandles(&session, &connect, &ws);
        return qfalse;
    }
    *sessionOut = session;
    *connectOut = connect;
    *wsOut = ws;
    return qtrue;
}

static void CL_TwitchDecodeTag(const char* src, int len, char* out, int outSize) {
    int i = 0, n = 0;

    if (!out || outSize <= 0) {
        return;
    }
    while (i < len && n < outSize - 1) {
        char c = src[i++];

        if (c == '\\' && i < len) {
            char e = src[i++];

            c = (e == 's') ? ' ' : (e == ':') ? ';' : (e == 'r') ? '\r' : (e == 'n') ? '\n' : e;
        }
        if ((unsigned char)c >= 0x20 && c != 0x7f) {
            out[n++] = c;
        }
    }
    out[n] = '\0';
}

static void CL_TwitchHandleIrcLine(HINTERNET ws, const char* line) {
    const char* p = line;
    const char* space;
    const char* bang;
    const char* colon;
    char login[TWITCH_NICK_MAX];
    char display[TWITCH_NICK_MAX];
    char text[TWITCH_TEXT_MAX];
    const char* nick;
    int n;

    login[0] = display[0] = '\0';
    if (*p == '@') {
        const char *tags = p + 1, *tagsEnd = strchr(tags, ' ');

        if (!tagsEnd) {
            return;
        }
        space = tags;
        while (space < tagsEnd) {
            const char* semi = memchr(space, ';', (size_t)(tagsEnd - space));
            const char* end = semi ? semi : tagsEnd;

            if (end - space > 13 && !Q_strncmp(space, "display-name=", 13)) {
                CL_TwitchDecodeTag(space + 13, (int)(end - (space + 13)), display, sizeof(display));
                break;
            }
            space = semi ? semi + 1 : tagsEnd;
        }
        p = tagsEnd + 1;
    }
    if (*p == ':') {
        p++;
        bang = strchr(p, '!');
        space = strchr(p, ' ');
        if (space) {
            if (bang && bang < space) {
                n = (int)(bang - p);
            } else {
                n = (int)(space - p);
            }
            if (n > TWITCH_NICK_MAX - 1) {
                n = TWITCH_NICK_MAX - 1;
            }
            memcpy(login, p, (size_t)n);
            login[n] = '\0';
            p = space + 1;
        } else {
            return;
        }
    }
    if (!Q_strncmp(p, "PING", 4) && (p[4] == ' ' || p[4] == '\0')) {
        char pong[256];
        const char* arg = strchr(p, ':');

        Com_sprintf(pong, sizeof(pong), "PONG %s\r\n", arg ? arg : ":tmi.twitch.tv");
        CL_TwitchSend(ws, pong);
        return;
    }
    if (Q_strncmp(p, "PRIVMSG", 7) || (p[7] != ' ' && p[7] != '\0')) {
        return;
    }
    space = strchr(p, ' ');
    if (!space) {
        return;
    }
    colon = strchr(space + 1, ':');
    if (!colon) {
        return;
    }
    nick = display[0] ? display : login;
    if (!nick[0]) {
        return;
    }
    p = colon + 1;
    if ((unsigned char)*p == 0x01) {
        p++;
        if (!Q_strncmp(p, "ACTION ", 7)) {
            p += 7;
        }
    }
    n = 0;
    while (*p && n < (int)sizeof(text) - 1) {
        unsigned char c = (unsigned char)*p++;

        if (c == 0x01) {
            break;
        }
        if (c == '\r' || c == '\n') {
            break;
        }
        if (c < 0x20 && c != '\t') {
            continue;
        }
        if (c == '\t') {
            c = ' ';
        }
        text[n++] = (char)c;
    }
    while (n > 0 && text[n - 1] == ' ') {
        n--;
    }
    text[n] = '\0';
    if (text[0]) {
        CL_TwitchQueueMessage(nick, text);
    }
}

static void CL_TwitchThread(void* unused) {
    HINTERNET session = NULL, connect = NULL, ws = NULL;
    char activeChannel[TWITCH_CHANNEL_MAX];
    char acc[4096];
    int accLen = 0;
    int backoff = 0, nextAttempt = 0, lastRecvOk = 0;

    (void)unused;
    activeChannel[0] = '\0';
    for (;;) {
        char desired[TWITCH_CHANNEL_MAX];
        qboolean running;
        DWORD read = 0, err;
        WINHTTP_WEB_SOCKET_BUFFER_TYPE btype = WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE;
        char buf[2048];
        int now;

        Sys_MutexLock(twitchShared.mutex);
        running = twitchShared.running;
        Q_strncpyz(desired, twitchShared.desired, sizeof(desired));
        Sys_MutexUnlock(twitchShared.mutex);
        if (!running) {
            break;
        }
        if (Q_stricmp(desired, activeChannel)) {
            CL_TwitchCloseHandles(&session, &connect, &ws);
            activeChannel[0] = '\0';
            backoff = 0;
            nextAttempt = 0;
            accLen = 0;
            if (!desired[0]) {
                CL_TwitchSetWorkerStatus("off");
                Sys_Sleep(100);
                continue;
            }
        }
        if (!desired[0]) {
            Sys_Sleep(100);
            continue;
        }
        now = Sys_Milliseconds();
        if (!ws) {
            char st[64];

            if (now < nextAttempt) {
                Sys_Sleep(100);
                continue;
            }
            Com_sprintf(st, sizeof(st), "connecting #%s", desired);
            CL_TwitchSetWorkerStatus(st);
            if (!CL_TwitchWssOpen(desired, &session, &connect, &ws)) {
                CL_TwitchCloseHandles(&session, &connect, &ws);
                Com_sprintf(st, sizeof(st), "offline (retrying #%s)", desired);
                CL_TwitchSetWorkerStatus(st);
                backoff = backoff ? (backoff < 30000 ? backoff * 2 : 30000) : 5000;
                nextAttempt = now + backoff;
                Sys_Sleep(100);
                continue;
            }
            Q_strncpyz(activeChannel, desired, sizeof(activeChannel));
            backoff = 0;
            accLen = 0;
            lastRecvOk = now;
            Com_sprintf(st, sizeof(st), "connected #%s", desired);
            CL_TwitchSetWorkerStatus(st);
        }
        err = WinHttpWebSocketReceive(ws, buf, sizeof(buf), &read, &btype);
        if (err == ERROR_SUCCESS) {
            lastRecvOk = Sys_Milliseconds();
            if (btype == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
                CL_TwitchCloseHandles(&session, &connect, &ws);
                activeChannel[0] = '\0';
                CL_TwitchSetWorkerStatus("disconnected (retrying)");
                continue;
            }
            if ((btype == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE ||
                 btype == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE) && read > 0) {
                DWORD i;

                if ((int)read >= (int)sizeof(acc) - accLen) {
                    accLen = 0;
                }
                if ((int)read < (int)sizeof(acc) - accLen) {
                    memcpy(acc + accLen, buf, read);
                    accLen += (int)read;
                }
                for (i = 0; i < (DWORD)accLen; i++) {
                    if (acc[i] == '\n') {
                        char line[4096];
                        int len = (int)i;
                        int s;

                        if (len > 0 && acc[len - 1] == '\r') {
                            len--;
                        }
                        if (len >= (int)sizeof(line)) {
                            len = (int)sizeof(line) - 1;
                        }
                        memcpy(line, acc, (size_t)len);
                        line[len] = '\0';
                        CL_TwitchHandleIrcLine(ws, line);
                        for (s = (int)i + 1; s < accLen; s++) {
                            acc[s - (int)i - 1] = acc[s];
                        }
                        accLen -= (int)i + 1;
                        i = (DWORD)-1;
                    }
                }
            }
            continue;
        }
        if (err == ERROR_WINHTTP_TIMEOUT) {
            if (Sys_Milliseconds() - lastRecvOk > 180000) {
                CL_TwitchCloseHandles(&session, &connect, &ws);
                activeChannel[0] = '\0';
                CL_TwitchSetWorkerStatus("disconnected (retrying)");
            }
            continue;
        }
        CL_TwitchCloseHandles(&session, &connect, &ws);
        activeChannel[0] = '\0';
        Com_sprintf(buf, sizeof(buf), "offline (error %lu, retrying)", (unsigned long)err);
        CL_TwitchSetWorkerStatus(buf);
        backoff = backoff ? (backoff < 30000 ? backoff * 2 : 30000) : 5000;
        nextAttempt = Sys_Milliseconds() + backoff;
    }
    CL_TwitchCloseHandles(&session, &connect, &ws);
}
#endif

static void CL_TwitchSanitize(const char* in, char* out, int outSize, qboolean keepAll) {
    int n = 0;

    if (!out || outSize <= 0) {
        return;
    }
    out[0] = '\0';
    if (!in) {
        return;
    }
    while (*in && n < outSize - 1) {
        unsigned char c = (unsigned char)*in++;

        if (c == '"' || c == '\\' || c == ';') {
            c = (c == ';' && keepAll) ? ':' : '\'';
        }
        if (c == '\r' || c == '\n' || c == '\t') {
            c = ' ';
        }
        if (c < 0x20 || c == 0x7f) {
            continue;
        }
        out[n++] = (char)c;
    }
    while (n > 0 && out[n - 1] == ' ') {
        n--;
    }
    out[n] = '\0';
}

static void CL_TwitchInit(void) {
    cl_twitchChannel = Cvar_Get("cl_twitchChannel", "", CVAR_ARCHIVE | CVAR_USERSAVE);
    cl_twitchStatus = Cvar_Get("cl_twitchStatus", "off", CVAR_ROM);
    Cvar_SetDescription(cl_twitchChannel,
                        "Twitch channel login or URL (for example twitch.tv/name). Twitch chat is shown only in your own chat overlay; empty turns it off.");
    Cvar_SetDescription(cl_twitchStatus, "Twitch channel chat connection status.");
    if (!twitchShared.mutex) {
        twitchShared.mutex = Sys_MutexCreate();
    }
    if (!twitchShared.mutex) {
        return;
    }
    Sys_MutexLock(twitchShared.mutex);
    twitchShared.running = qtrue;
    twitchShared.desired[0] = '\0';
    twitchShared.workerStatus[0] = '\0';
    twitchShared.head = twitchShared.tail = twitchShared.count = 0;
    Sys_MutexUnlock(twitchShared.mutex);
    twitchLastChannel[0] = '\0';
    twitchLastStatus[0] = '\0';
#ifdef _WIN32
    if (!twitchShared.threadStarted) {
        void* handle = Sys_ThreadCreate(CL_TwitchThread, NULL);

        twitchShared.threadStarted = (handle != NULL) ? qtrue : qfalse;
    }
    if (!twitchShared.threadStarted) {
        Com_Printf("Twitch: worker thread unavailable; Twitch chat disabled\n");
    }
#else
    Cvar_Set("cl_twitchStatus", "unsupported on this platform");
#endif
}

static void CL_TwitchFrame(void) {
    char norm[TWITCH_CHANNEL_MAX];
    char status[64];
    int i;

    if (!cl_twitchChannel || !twitchShared.mutex) {
        return;
    }
    CL_TwitchNormalizeChannel(cl_twitchChannel->string, norm, sizeof(norm));
    if (Q_stricmp(norm, twitchLastChannel)) {
        Q_strncpyz(twitchLastChannel, norm, sizeof(twitchLastChannel));
        Sys_MutexLock(twitchShared.mutex);
        Q_strncpyz(twitchShared.desired, norm, sizeof(twitchShared.desired));
        twitchShared.generation++;
        twitchShared.head = twitchShared.tail = twitchShared.count = 0;
        Sys_MutexUnlock(twitchShared.mutex);
        Cvar_Set("cl_twitchStatus", norm[0] ? "connecting" : "off");
        twitchLastStatus[0] = '\0';
    }
    Sys_MutexLock(twitchShared.mutex);
    Q_strncpyz(status, twitchShared.workerStatus, sizeof(status));
    Sys_MutexUnlock(twitchShared.mutex);
    if (status[0] && Q_stricmp(status, twitchLastStatus)) {
        Q_strncpyz(twitchLastStatus, status, sizeof(twitchLastStatus));
        Cvar_Set("cl_twitchStatus", status);
        Com_Printf("Twitch: %s\n", status);
    }
    for (i = 0; i < 16; i++) {
        twitchMsg_t msg;
        char nick[TWITCH_NICK_MAX * 2];
        char text[TWITCH_TEXT_MAX * 2];
        char cmdline[1200];
        qboolean have = qfalse;

        Sys_MutexLock(twitchShared.mutex);
        if (twitchShared.count > 0) {
            msg = twitchShared.queue[twitchShared.head];
            twitchShared.head = (twitchShared.head + 1) % TWITCH_MAX_QUEUE;
            twitchShared.count--;
            have = qtrue;
        }
        Sys_MutexUnlock(twitchShared.mutex);
        if (!have) {
            break;
        }
        if (!cgvm || clc.state != CA_ACTIVE) {
            continue;
        }
        CL_TwitchSanitize(msg.nick, nick, sizeof(nick), qtrue);
        CL_TwitchSanitize(msg.text, text, sizeof(text), qtrue);
        if (!nick[0] || !text[0]) {
            continue;
        }
        Com_sprintf(cmdline, sizeof(cmdline), "twitchchat \"%s\" \"%s\"", nick, text);
        Cmd_TokenizeString(cmdline);
        CL_GameCommand();
    }
}

static void CL_TwitchShutdown(void) {
    if (!twitchShared.mutex) {
        return;
    }
    Sys_MutexLock(twitchShared.mutex);
    twitchShared.running = qfalse;
    twitchShared.desired[0] = '\0';
    twitchShared.generation++;
    twitchShared.head = twitchShared.tail = twitchShared.count = 0;
    Sys_MutexUnlock(twitchShared.mutex);
    twitchLastChannel[0] = '\0';
}
