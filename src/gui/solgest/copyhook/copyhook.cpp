// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

// Gestore di copia di Esplora file per ESCO Docs (ICopyHookW). Esplora file lo chiama prima di
// spostare, rinominare o eliminare una cartella. Le cartelle protette le scrive ESCO Docs in
// HKCU\Software\<vendor>\<nome>\Protected\<account>, valori «tipo|percorso»:
//   root            radice di sincronizzazione
//   group:projects  cartella «Progetti»
//   group:future    cartella «Progetti futuri»
//   space:*         cartella di uno spazio (space:future = progetto futuro)
//
// - Una cartella protetta non si rinomina, non si sposta e non si elimina: messaggio e operazione annullata.
// - Un progetto futuro trascinato in «Progetti» vuol dire pubblicarlo: conferma con il testo del sito e, se
//   l'utente conferma, ESCO Docs (escodocs.exe --solgest-publish) chiama SolGest e sposta la cartella da sé.
//   Esplora file non sposta niente: così non resta mai una cartella a metà.
// - Le copie sono sempre ammesse.
//
// Niente Qt e niente eccezioni: la DLL gira dentro explorer.exe. Ogni errore lascia passare l'operazione.

#include "copyhookconfig.h"

#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>

#include <new>
#include <string>
#include <vector>

namespace {

// {8E5C3F4A-2B7D-4E61-9C1A-5D3F7B2E9A41}, lo stesso che ESCO Docs registra (solgestorganizer.cpp)
const CLSID CLSID_EscoDocsCopyHook = {0x8e5c3f4a, 0x2b7d, 0x4e61, {0x9c, 0x1a, 0x5d, 0x3f, 0x7b, 0x2e, 0x9a, 0x41}};

HMODULE g_module = nullptr;
LONG g_objects = 0;
LONG g_locks = 0;

struct ProtectedItem
{
    std::wstring kind;
    std::wstring path;
    std::wstring account;
};

std::wstring normalized(const wchar_t *path)
{
    std::wstring p = path ? path : L"";
    while (p.size() > 3 && (p.back() == L'\\' || p.back() == L'/')) {
        p.pop_back();
    }
    for (auto &c : p) {
        if (c == L'/') {
            c = L'\\';
        }
    }
    return p;
}

bool samePath(const std::wstring &a, const std::wstring &b)
{
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

std::wstring parentOf(const std::wstring &path)
{
    const auto pos = path.find_last_of(L'\\');
    return pos == std::wstring::npos ? std::wstring() : path.substr(0, pos);
}

std::wstring nameOf(const std::wstring &path)
{
    const auto pos = path.find_last_of(L'\\');
    return pos == std::wstring::npos ? path : path.substr(pos + 1);
}

std::vector<ProtectedItem> readProtected()
{
    std::vector<ProtectedItem> items;
    HKEY base = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, ESCODOCS_REGISTRY_KEY L"\\Protected", 0, KEY_READ, &base) != ERROR_SUCCESS) {
        return items;
    }
    wchar_t account[256];
    for (DWORD i = 0;; ++i) {
        DWORD accountLen = ARRAYSIZE(account);
        if (RegEnumKeyExW(base, i, account, &accountLen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
            break;
        }
        HKEY key = nullptr;
        if (RegOpenKeyExW(base, account, 0, KEY_READ, &key) != ERROR_SUCCESS) {
            continue;
        }
        wchar_t name[64];
        wchar_t data[2048];
        for (DWORD j = 0;; ++j) {
            DWORD nameLen = ARRAYSIZE(name);
            DWORD dataLen = sizeof(data) - sizeof(wchar_t);
            DWORD type = 0;
            const LONG r = RegEnumValueW(key, j, name, &nameLen, nullptr, &type, reinterpret_cast<BYTE *>(data), &dataLen);
            if (r == ERROR_NO_MORE_ITEMS) {
                break;
            }
            if (r != ERROR_SUCCESS || type != REG_SZ) {
                continue;
            }
            data[dataLen / sizeof(wchar_t)] = L'\0';
            const std::wstring value = data;
            const auto sep = value.find(L'|');
            if (sep == std::wstring::npos) {
                continue;
            }
            items.push_back({value.substr(0, sep), normalized(value.substr(sep + 1).c_str()), account});
        }
        RegCloseKey(key);
    }
    RegCloseKey(base);
    return items;
}

const ProtectedItem *find(const std::vector<ProtectedItem> &items, const std::wstring &path)
{
    for (const auto &item : items) {
        if (samePath(item.path, path)) {
            return &item;
        }
    }
    return nullptr;
}

const ProtectedItem *groupOf(const std::vector<ProtectedItem> &items, const std::wstring &account, const wchar_t *kind)
{
    for (const auto &item : items) {
        if (item.account == account && item.kind == kind) {
            return &item;
        }
    }
    return nullptr;
}

void startPublish(const std::wstring &folder)
{
    wchar_t dll[MAX_PATH];
    const DWORD len = GetModuleFileNameW(g_module, dll, ARRAYSIZE(dll));
    if (len == 0 || len == ARRAYSIZE(dll)) {
        return;
    }
    const std::wstring exe = parentOf(dll) + L"\\" ESCODOCS_EXECUTABLE L".exe";
    const std::wstring args = L"--solgest-publish \"" + folder + L"\"";
    ShellExecuteW(nullptr, L"open", exe.c_str(), args.c_str(), nullptr, SW_SHOWNORMAL);
}

// testi in italiano con i caratteri accentati scritti come \u: il file si compila con qualunque codifica
const wchar_t *kTitle = ESCODOCS_APP_NAME;

UINT handle(HWND hwnd, UINT func, const std::wstring &src, const std::wstring &dest)
{
    if (func == FO_COPY) {
        return IDYES;
    }
    const auto items = readProtected();
    const ProtectedItem *item = find(items, src);
    if (!item) {
        return IDYES;
    }
    const std::wstring name = nameOf(src);

    if (func == FO_MOVE && item->kind == L"space:future") {
        const ProtectedItem *projects = groupOf(items, item->account, L"group:projects");
        if (projects && samePath(parentOf(dest), projects->path) && samePath(nameOf(dest), name)) {
            const std::wstring title = L"Pubblicare «" + name + L"»?";
            const int answer =
                MessageBoxW(hwnd, L"Pubblicare il progetto? Diventerà visibile a tutti in Panoramica e la cartella passerà in Progetti con lo stesso numero.",
                    title.c_str(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
            if (answer == IDYES) {
                startPublish(src);
            }
            // in ogni caso Esplora file non sposta niente: se l'utente ha confermato la sposta ESCO Docs
            return IDNO;
        }
    }

    std::wstring text;
    if (func == FO_DELETE) {
        text = L"«" + name + L"» non si elimina: è una cartella di SolGest. I file e le cartelle dentro si possono eliminare come sempre.";
    } else {
        text = L"«" + name + L"» non si rinomina e non si sposta: nome e posto li decide SolGest.";
        if (item->kind == L"space:future") {
            text += L"\n\nPer pubblicare il progetto trascina la cartella in «Progetti».";
        }
    }
    MessageBoxW(hwnd, text.c_str(), kTitle, MB_OK | MB_ICONINFORMATION);
    return IDNO;
}

class CopyHook final : public ICopyHookW
{
public:
    CopyHook() { InterlockedIncrement(&g_objects); }
    ~CopyHook() { InterlockedDecrement(&g_objects); }

    IFACEMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv) {
            return E_POINTER;
        }
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IShellCopyHookW)) {
            *ppv = static_cast<ICopyHookW *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&_refs); }
    IFACEMETHODIMP_(ULONG) Release() override
    {
        const ULONG refs = InterlockedDecrement(&_refs);
        if (refs == 0) {
            delete this;
        }
        return refs;
    }

    IFACEMETHODIMP_(UINT) CopyCallback(HWND hwnd, UINT wFunc, UINT, PCWSTR pszSrcFile, DWORD, PCWSTR pszDestFile, DWORD) override
    {
        return handle(hwnd, wFunc, normalized(pszSrcFile), normalized(pszDestFile));
    }

private:
    LONG _refs = 1;
};

class Factory final : public IClassFactory
{
public:
    IFACEMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv) {
            return E_POINTER;
        }
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
            *ppv = static_cast<IClassFactory *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return 2; }
    IFACEMETHODIMP_(ULONG) Release() override { return 1; }

    IFACEMETHODIMP CreateInstance(IUnknown *outer, REFIID riid, void **ppv) override
    {
        if (outer) {
            return CLASS_E_NOAGGREGATION;
        }
        auto *hook = new (std::nothrow) CopyHook();
        if (!hook) {
            return E_OUTOFMEMORY;
        }
        const HRESULT hr = hook->QueryInterface(riid, ppv);
        hook->Release();
        return hr;
    }
    IFACEMETHODIMP LockServer(BOOL lock) override
    {
        lock ? InterlockedIncrement(&g_locks) : InterlockedDecrement(&g_locks);
        return S_OK;
    }
};

Factory g_factory;

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void **ppv)
{
    if (!IsEqualCLSID(clsid, CLSID_EscoDocsCopyHook)) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    return g_factory.QueryInterface(riid, ppv);
}

STDAPI DllCanUnloadNow()
{
    return (g_objects == 0 && g_locks == 0) ? S_OK : S_FALSE;
}
