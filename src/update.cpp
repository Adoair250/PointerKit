// 新しいバージョンの確認と自動更新
//  ・確認：GitHub に「最新のバージョン番号」を問い合わせるだけ（設定や操作の内容は送らない）
//  ・更新：最新バージョンの zip をダウンロード → SHA-256 を照合 → 展開 → exe のバージョンを確認 → 入れ替えて再起動
#include "pointerkit.h"
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <string>
#include <vector>

static const wchar_t kRepoApiPath[] = L"/repos/Adoair250/PointerKit/releases/latest";

static SRWLOCK g_updLock = SRWLOCK_INIT;
static std::wstring g_updLatest, g_updZipUrl, g_updZipName, g_updSha;   // 最後に確認した最新バージョンの情報
static volatile LONG g_updBusy = 0;

std::wstring UpdateLatestVersion() {
    AcquireSRWLockShared(&g_updLock);
    std::wstring r = g_updLatest;
    ReleaseSRWLockShared(&g_updLock);
    return r;
}

// "2.4.10" → {2,4,10}
static std::vector<int> ParseVer(const std::wstring& s) {
    std::vector<int> v;
    int cur = -1;
    for (wchar_t ch : s) {
        if (ch >= L'0' && ch <= L'9') cur = (cur < 0 ? 0 : cur * 10) + (ch - L'0');
        else if (ch == L'.') { v.push_back(cur < 0 ? 0 : cur); cur = -1; }
        else if (cur >= 0 || !v.empty()) break;
    }
    if (cur >= 0) v.push_back(cur);
    return v;
}
bool IsNewerVersion(const std::wstring& latest, const std::wstring& current) {
    auto a = ParseVer(latest), b = ParseVer(current);
    if (a.empty()) return false;
    size_t n = std::max(a.size(), b.size());
    a.resize(n, 0); b.resize(n, 0);
    return a > b;
}
static bool SameVersion(const std::wstring& x, const std::wstring& y) {
    auto a = ParseVer(x), b = ParseVer(y);
    size_t n = std::max(a.size(), b.size());
    a.resize(n, 0); b.resize(n, 0);
    return !a.empty() && a == b;
}

static std::wstring Widen(const std::string& s) {
    std::wstring w;
    for (unsigned char ch : s) w += (wchar_t)ch;   // ここで扱うのは ASCII だけ
    return w;
}

// https の GET。body に受け取るか、file に保存する
static bool HttpGet(const std::wstring& url, std::string* body, HANDLE file, size_t maxBytes) {
    URL_COMPONENTSW uc = { sizeof(uc) };
    wchar_t host[256] = {}, path[2048] = {};
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) return false;
    std::wstring ua = std::wstring(L"PointerKit/") + POINTERKIT_VERSION;
    HINTERNET ses = WinHttpOpen(ua.c_str(), 4 /*WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY*/, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) ses = WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return false;
    WinHttpSetTimeouts(ses, 10000, 10000, 15000, 30000);
    bool ok = false;
    HINTERNET con = WinHttpConnect(ses, host, uc.nPort, 0);
    HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    if (req && WinHttpSendRequest(req, L"Accept: application/vnd.github+json\r\n", (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(req, nullptr)) {
        DWORD status = 0, sz = sizeof(status);
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
        if (status == 200) {
            ok = true;
            char buf[16384];
            size_t total = 0;
            DWORD got = 0;
            while (WinHttpReadData(req, buf, sizeof(buf), &got) && got > 0) {
                total += got;
                if (total > maxBytes) { ok = false; break; }
                if (body) body->append(buf, got);
                if (file) { DWORD w = 0; if (!WriteFile(file, buf, got, &w, nullptr) || w != got) { ok = false; break; } }
            }
        }
    }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return ok;
}

// JSON の "key":"value" を pos 以降から探す（簡易）
static bool JsonStr(const std::string& j, const char* key, size_t from, size_t to, std::string& out, size_t* at = nullptr) {
    std::string k = std::string("\"") + key + "\"";
    size_t p = j.find(k, from);
    if (p == std::string::npos || p >= to) return false;
    size_t c = j.find(':', p + k.size());
    if (c == std::string::npos) return false;
    size_t q1 = j.find_first_not_of(" \t\r\n", c + 1);
    if (q1 == std::string::npos || j[q1] != '"') return false;
    size_t q2 = j.find('"', q1 + 1);
    if (q2 == std::string::npos || q2 - q1 > 2048) return false;
    out = j.substr(q1 + 1, q2 - q1 - 1);
    if (at) *at = p;
    return true;
}
static bool IsHex64(const std::string& s, size_t p) {
    if (p + 64 > s.size()) return false;
    for (size_t i = 0; i < 64; i++) if (!isxdigit((unsigned char)s[p + i])) return false;
    return p + 64 == s.size() || !isxdigit((unsigned char)s[p + 64]);
}

static bool FetchLatest() {
    std::string j;
    if (!HttpGet(std::wstring(L"https://api.github.com") + kRepoApiPath, &j, nullptr, 1024 * 1024)) return false;
    std::string tag;
    if (!JsonStr(j, "tag_name", 0, j.size(), tag)) return false;
    std::wstring ver;
    for (char ch : tag) if ((ch >= '0' && ch <= '9') || ch == '.') ver += (wchar_t)ch;   // "v2.5.0" → "2.5.0"
    if (ver.empty()) return false;

    // 添付ファイルの中から PointerKit-<バージョン>.zip を探す
    std::string zipUrl, zipName, sha;
    size_t from = 0, at = 0;
    std::string u;
    while (JsonStr(j, "browser_download_url", from, j.size(), u, &at)) {
        from = at + 1;
        size_t slash = u.rfind('/');
        std::string name = slash == std::string::npos ? u : u.substr(slash + 1);
        if (name.size() > 4 && name.compare(name.size() - 4, 4, ".zip") == 0 && name.rfind("PointerKit", 0) == 0) {
            zipUrl = u; zipName = name;
            // 同じ添付ファイルの "digest": "sha256:..."（この URL より前、ひとつ前の添付ファイルより後）
            size_t prev = j.rfind("\"browser_download_url\"", at == 0 ? 0 : at - 1);
            size_t start = (prev == std::string::npos || prev >= at) ? 0 : prev + 1;
            std::string d;
            size_t dat = 0, f2 = start;
            while (JsonStr(j, "digest", f2, at, d, &dat)) {
                f2 = dat + 1;
                if (d.rfind("sha256:", 0) == 0 && IsHex64(d, 7)) sha = d.substr(7, 64);
            }
            break;
        }
    }
    // digest が無ければ、リリース説明に書いた SHA-256 を使う（「zip の名前 … 64桁の16進」）
    if (!zipName.empty() && sha.empty()) {
        size_t p = j.find("\"body\"");
        while (p != std::string::npos && (p = j.find(zipName, p + 1)) != std::string::npos) {
            for (size_t q = p + zipName.size(); q < j.size() && q < p + zipName.size() + 120; q++)
                if (IsHex64(j, q) && (q == 0 || !isxdigit((unsigned char)j[q - 1]))) { sha = j.substr(q, 64); break; }
            if (!sha.empty()) break;
        }
    }
    // ダウンロード先は GitHub の自分のリポジトリだけ
    if (zipUrl.rfind("https://github.com/Adoair250/PointerKit/releases/download/", 0) != 0) { zipUrl.clear(); }
    for (auto& ch : sha) ch = (char)tolower((unsigned char)ch);

    AcquireSRWLockExclusive(&g_updLock);
    g_updLatest = ver;
    g_updZipUrl = Widen(zipUrl);
    g_updZipName = Widen(zipName);
    g_updSha = Widen(sha);
    ReleaseSRWLockExclusive(&g_updLock);
    return true;
}

struct UpdArg { HWND notify; bool manual; };
static DWORD WINAPI CheckThread(LPVOID p) {
    UpdArg a = *(UpdArg*)p;
    delete (UpdArg*)p;
    int result = 0;   // 0=確認できない 1=最新 2=新しいバージョンあり
    if (FetchLatest()) result = IsNewerVersion(UpdateLatestVersion(), POINTERKIT_VERSION) ? 2 : 1;
    InterlockedExchange(&g_updBusy, 0);
    PostMessageW(a.notify, WM_UPDATERESULT, result, a.manual ? 1 : 0);
    return 0;
}

void StartUpdateCheck(HWND notify, bool manual) {
    if (InterlockedCompareExchange(&g_updBusy, 1, 0) != 0) return;   // 確認中・更新中
    HANDLE t = CreateThread(nullptr, 0, CheckThread, new UpdArg{ notify, manual }, 0, nullptr);
    if (t) CloseHandle(t);
    else InterlockedExchange(&g_updBusy, 0);
}

void OpenReleasePage() {
    ShellExecuteW(nullptr, L"open", L"https://github.com/Adoair250/PointerKit/releases/latest", nullptr, nullptr, SW_SHOWNORMAL);
}

// ---------------------------------------------------------------------------
// 自動更新
// ---------------------------------------------------------------------------
static std::wstring FileSha256(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return L"";
    BCRYPT_ALG_HANDLE alg = nullptr; BCRYPT_HASH_HANDLE h = nullptr;
    std::wstring r;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
        BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0) {
        char buf[65536]; DWORD got = 0; bool ok = true;
        while (ReadFile(f, buf, sizeof(buf), &got, nullptr) && got > 0)
            if (BCryptHashData(h, (PUCHAR)buf, got, 0) != 0) { ok = false; break; }
        UCHAR dig[32];
        if (ok && BCryptFinishHash(h, dig, 32, 0) == 0) {
            static const wchar_t* hx = L"0123456789abcdef";
            for (UCHAR c : dig) { r += hx[c >> 4]; r += hx[c & 15]; }
        }
    }
    if (h) BCryptDestroyHash(h);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(f);
    return r;
}
static std::wstring ExeFileVersion(const std::wstring& path) {
    DWORD dummy = 0, n = GetFileVersionInfoSizeW(path.c_str(), &dummy);
    if (!n) return L"";
    std::vector<BYTE> buf(n);
    if (!GetFileVersionInfoW(path.c_str(), 0, n, buf.data())) return L"";
    VS_FIXEDFILEINFO* fi = nullptr; UINT len = 0;
    if (!VerQueryValueW(buf.data(), L"\\", (void**)&fi, &len) || !fi) return L"";
    return std::to_wstring(HIWORD(fi->dwFileVersionMS)) + L"." + std::to_wstring(LOWORD(fi->dwFileVersionMS)) + L"." +
           std::to_wstring(HIWORD(fi->dwFileVersionLS));
}
static void DeleteTree(const std::wstring& dir) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring n = fd.cFileName;
            if (n == L"." || n == L"..") continue;
            std::wstring p = dir + L"\\" + n;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) DeleteTree(p);
            else { SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL); DeleteFileW(p.c_str()); }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}
static std::wstring FindFile(const std::wstring& dir, const wchar_t* name, int depth = 0) {
    if (depth > 3) return L"";
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    std::wstring r;
    if (h == INVALID_HANDLE_VALUE) return r;
    do {
        std::wstring n = fd.cFileName;
        if (n == L"." || n == L"..") continue;
        std::wstring p = dir + L"\\" + n;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (r.empty()) r = FindFile(p, name, depth + 1); }
        else if (!_wcsicmp(n.c_str(), name)) r = p;
    } while (r.empty() && FindNextFileW(h, &fd));
    FindClose(h);
    return r;
}
std::wstring UpdateWorkDir() {
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp);
    return std::wstring(tmp) + L"PointerKit-update";
}

static DWORD WINAPI DownloadThread(LPVOID p) {
    HWND notify = (HWND)p;
    auto* res = new DlResult;
    AcquireSRWLockShared(&g_updLock);
    std::wstring ver = g_updLatest, url = g_updZipUrl, sha = g_updSha;
    ReleaseSRWLockShared(&g_updLock);
    std::wstring work = UpdateWorkDir();
    do {
        if (url.empty()) { res->error = L"最新バージョンのファイルが見つかりませんでした。"; break; }
        if (sha.size() != 64) { res->error = L"最新バージョンの確認用の値（SHA-256）が見つからないため、安全のため自動更新をやめました。"; break; }
        DeleteTree(work);
        CreateDirectoryW(work.c_str(), nullptr);
        std::wstring zip = work + L"\\update.zip";
        HANDLE f = CreateFileW(zip.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) { res->error = L"一時フォルダに保存できませんでした。"; break; }
        bool ok = HttpGet(url, nullptr, f, 50 * 1024 * 1024);
        CloseHandle(f);
        if (!ok) { res->error = L"ダウンロードできませんでした。インターネットにつながっているか確かめてください。"; break; }
        if (FileSha256(zip) != sha) { res->error = L"ダウンロードしたファイルが正しくありませんでした（SHA-256 が一致しません）。安全のため更新をやめました。"; break; }
        // Windows 標準の tar で展開
        wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
        std::wstring out = work + L"\\x";
        CreateDirectoryW(out.c_str(), nullptr);
        std::wstring cmd = L"\"" + std::wstring(sys) + L"\\tar.exe\" -xf \"" + zip + L"\" -C \"" + out + L"\"";
        STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi = {};
        si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
        std::vector<wchar_t> cl(cmd.begin(), cmd.end()); cl.push_back(0);
        if (!CreateProcessW(nullptr, cl.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, work.c_str(), &si, &pi)) {
            res->error = L"ダウンロードしたファイルを展開できませんでした。"; break;
        }
        WaitForSingleObject(pi.hProcess, 60000);
        DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        std::wstring exe = FindFile(out, L"PointerKit.exe");
        if (code != 0 || exe.empty()) { res->error = L"ダウンロードしたファイルを展開できませんでした。"; break; }
        if (!SameVersion(ExeFileVersion(exe), ver)) { res->error = L"ダウンロードした PointerKit のバージョンが想定と違ったため、更新をやめました。"; break; }
        res->exe = exe;
    } while (false);
    InterlockedExchange(&g_updBusy, 0);
    PostMessageW(notify, WM_UPDATEREADY, 0, (LPARAM)res);
    return 0;
}

bool StartUpdateDownload(HWND notify) {
    if (InterlockedCompareExchange(&g_updBusy, 1, 0) != 0) return false;
    HANDLE t = CreateThread(nullptr, 0, DownloadThread, (LPVOID)notify, 0, nullptr);
    if (t) { CloseHandle(t); return true; }
    InterlockedExchange(&g_updBusy, 0);
    return false;
}

// 新しい exe に入れ替えて起動する（成功したら呼び出し側は終了する）
bool InstallUpdate(const std::wstring& newExe, std::wstring& error) {
    wchar_t me[MAX_PATH]; GetModuleFileNameW(nullptr, me, MAX_PATH);
    std::wstring cur = me, old = cur + L".old";
    SetFileAttributesW(old.c_str(), FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(old.c_str());
    // 動いている exe は名前の変更ならできる
    if (!MoveFileExW(cur.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        error = L"PointerKit.exe を置き換えられませんでした（フォルダに書き込めない可能性があります）。";
        return false;
    }
    if (!CopyFileW(newExe.c_str(), cur.c_str(), FALSE)) {
        MoveFileExW(old.c_str(), cur.c_str(), MOVEFILE_REPLACE_EXISTING);   // 元に戻す
        error = L"新しい PointerKit.exe をコピーできませんでした。元のバージョンのまま使えます。";
        return false;
    }
    std::wstring cmd = L"\"" + cur + L"\" /updated";
    std::vector<wchar_t> cl(cmd.begin(), cmd.end()); cl.push_back(0);
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(cur.c_str(), cl.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        DeleteFileW(cur.c_str());
        MoveFileExW(old.c_str(), cur.c_str(), MOVEFILE_REPLACE_EXISTING);   // 元に戻す
        error = L"新しい PointerKit を起動できませんでした。元のバージョンに戻しました。";
        return false;
    }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return true;
}

// 起動時の後片付け（前のバージョンの exe と一時フォルダ）
void CleanupAfterUpdate() {
    wchar_t me[MAX_PATH]; GetModuleFileNameW(nullptr, me, MAX_PATH);
    std::wstring old = std::wstring(me) + L".old";
    if (GetFileAttributesW(old.c_str()) != INVALID_FILE_ATTRIBUTES) {
        SetFileAttributesW(old.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(old.c_str());
    }
    std::wstring work = UpdateWorkDir();
    if (GetFileAttributesW(work.c_str()) != INVALID_FILE_ATTRIBUTES) DeleteTree(work);
}
