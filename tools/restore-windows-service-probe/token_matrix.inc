// token_matrix.inc -- disposable service-context token-composition diagnostic matrix.
//
// Included exactly once, at file scope, from service_probe.cpp (one translation unit).
// It reuses that file's helpers and adds NO change to the authoritative restricted-service proof.
//
// PURPOSE: measure how documented Windows APIs behave when a write-restricted token is composed
// with an AppContainer launch, inside the same LocalService/Session 0/System-integrity service
// context, using ONE disposable service (so ONE service SID) in two phases:
//   phase A: SERVICE_SID_TYPE_UNRESTRICTED -> derive tokens with CreateRestrictedToken and launch.
//   phase B: SERVICE_SID_TYPE_RESTRICTED   -> the real SCM-created restricted token (case R).
//
// NOT A SECURITY PROOF: every result of a derived token is SIMULATED-DIAGNOSTIC. Case R is the
// SCM-created token, but the AUTHORITATIVE proof is the existing workflow step, not this matrix.
// Only documented Windows APIs are used. No undocumented KernelBase/ntdll calls.
// Stages: T = token derivation, P = process creation, C = child startup, A = after startup.

#include <iomanip>
#include <memory>
#include <cstring>

namespace token_matrix {

// ---------------------------------------------------------------- text helpers
static std::wstring Ascii(const std::wstring& in) {
    std::wstring out;
    out.reserve(in.size());
    for (wchar_t c : in) out.push_back((c >= 32 && c <= 126 && c != L'|') ? c : L'?');
    return out;
}
static std::string ToNarrow(const std::wstring& s) {
    std::string out;
    out.reserve(s.size());
    for (wchar_t c : s) out.push_back((c >= 32 && c <= 126) || c == L'\n' ? static_cast<char>(c) : '?');
    return out;
}
static std::wstring Hex(unsigned long long value, int width = 0) {
    std::wstringstream s;
    s << std::hex << std::uppercase;
    if (width > 0) s << std::setw(width) << std::setfill(L'0');
    s << value;
    return s.str();
}
static std::wstring LuidText(const LUID& luid) {
    return L"0x" + Hex(static_cast<unsigned long>(luid.HighPart), 8) + Hex(luid.LowPart, 8);
}
static std::wstring SidTextSafe(PSID sid) {
    if (!sid || !IsValidSid(sid)) return L"<invalid-sid>";
    LPWSTR raw = nullptr;
    if (!ConvertSidToStringSidW(sid, &raw) || !raw) return L"<unconvertible-sid>";
    std::wstring text(raw);
    LocalFree(raw);
    return Ascii(text);
}
static std::wstring DecodeGroupAttributes(DWORD a) {
    std::wstring r;
    auto add = [&](bool on, const wchar_t* name) {
        if (!on) return;
        if (!r.empty()) r += L"+";
        r += name;
    };
    add((a & SE_GROUP_MANDATORY) != 0, L"MANDATORY");
    add((a & SE_GROUP_ENABLED_BY_DEFAULT) != 0, L"ENABLED_BY_DEFAULT");
    add((a & SE_GROUP_ENABLED) != 0, L"ENABLED");
    add((a & SE_GROUP_OWNER) != 0, L"OWNER");
    add((a & SE_GROUP_USE_FOR_DENY_ONLY) != 0, L"DENY_ONLY");
    add((a & SE_GROUP_INTEGRITY) != 0, L"INTEGRITY");
    add((a & SE_GROUP_INTEGRITY_ENABLED) != 0, L"INTEGRITY_ENABLED");
    add((a & SE_GROUP_RESOURCE) != 0, L"RESOURCE");
    add((a & SE_GROUP_LOGON_ID) == SE_GROUP_LOGON_ID, L"LOGON_ID");
    return r.empty() ? std::wstring(L"NONE") : r;
}
static void ReportText(const std::wstring& text) {
    std::wofstream out(std::filesystem::path(g_report_path), std::ios::app);
    if (!out) throw std::runtime_error("cannot append token-matrix report");
    out << text;
    if (text.empty() || text.back() != L'\n') out << L"\n";
    out.flush();
    if (!out) throw std::runtime_error("cannot flush token-matrix report");
}
static std::wstring FromUtf8Ascii(const char* text) {
    std::wstring out;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); p && *p; ++p)
        out.push_back(*p >= 32 && *p <= 126 ? static_cast<wchar_t>(*p) : L'?');
    return out;
}

// ---------------------------------------------------------------- DACL text (normalized)
static std::wstring DaclText(PACL acl) {
    if (!acl) return L"NULL-DACL";
    if (!IsValidAcl(acl)) return L"INVALID-DACL";
    std::wstring text = L"aces=" + std::to_wstring(acl->AceCount);
    for (DWORD i = 0; i < acl->AceCount; ++i) {
        void* raw = nullptr;
        if (!GetAce(acl, i, &raw) || !raw) {
            text += L";" + std::to_wstring(i) + L":unreadable";
            continue;
        }
        auto* header = static_cast<ACE_HEADER*>(raw);
        text += L";" + std::to_wstring(i) + L":type=" + std::to_wstring(header->AceType) +
            L",flags=0x" + Hex(header->AceFlags);
        if ((header->AceType == ACCESS_ALLOWED_ACE_TYPE || header->AceType == ACCESS_DENIED_ACE_TYPE) &&
            header->AceSize >= offsetof(ACCESS_ALLOWED_ACE, SidStart) + 8) {
            auto* ace = static_cast<ACCESS_ALLOWED_ACE*>(raw);
            text += L",mask=0x" + Hex(ace->Mask) + L",sid=" + SidTextSafe(&ace->SidStart);
        }
    }
    return text;
}
static std::wstring UserObjectDaclText(HANDLE object) {
    SECURITY_INFORMATION information = DACL_SECURITY_INFORMATION;
    DWORD needed = 0;
    SetLastError(ERROR_SUCCESS);
    const BOOL sized = GetUserObjectSecurity(object, &information, nullptr, 0, &needed);
    const DWORD sizing_gle = sized ? ERROR_SUCCESS : GetLastError();
    if (sized || sizing_gle != ERROR_INSUFFICIENT_BUFFER || needed == 0 || needed > 65536)
        return L"unavailable;sizing-gle=" + std::to_wstring(sizing_gle);
    std::vector<BYTE> storage(needed);
    SetLastError(ERROR_SUCCESS);
    const BOOL got = GetUserObjectSecurity(object, &information,
        reinterpret_cast<PSECURITY_DESCRIPTOR>(storage.data()), needed, &needed);
    const DWORD get_gle = got ? ERROR_SUCCESS : GetLastError();
    if (!got) return L"unavailable;gle=" + std::to_wstring(get_gle);
    BOOL present = FALSE, defaulted = FALSE;
    PACL dacl = nullptr;
    if (!GetSecurityDescriptorDacl(reinterpret_cast<PSECURITY_DESCRIPTOR>(storage.data()),
            &present, &dacl, &defaulted))
        return L"unavailable;dacl-parse-gle=" + std::to_wstring(GetLastError());
    return present ? DaclText(dacl) : std::wstring(L"NO-DACL");
}
static std::wstring FileDaclText(const std::wstring& path) {
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const DWORD status = GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
        nullptr, nullptr, &dacl, nullptr, &descriptor);
    if (status != ERROR_SUCCESS) return L"unavailable;status=" + std::to_wstring(status);
    const std::wstring text = DaclText(dacl);
    LocalFree(descriptor);
    return text;
}

static std::wstring RegistryAccessCheckText(HKEY key, HANDLE impersonation_token, ACCESS_MASK desired) {
    const SECURITY_INFORMATION information =
        OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
    DWORD needed = 0;
    const LSTATUS sizing = RegGetKeySecurity(key, information, nullptr, &needed);
    if (sizing != ERROR_INSUFFICIENT_BUFFER || needed == 0 || needed > 65536)
        return L"descriptor-unavailable;status=" + std::to_wstring(sizing);
    std::vector<BYTE> descriptor(needed);
    const LSTATUS fetched = RegGetKeySecurity(key, information,
        reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()), &needed);
    if (fetched != ERROR_SUCCESS)
        return L"descriptor-unavailable;status=" + std::to_wstring(fetched);
    GENERIC_MAPPING mapping{KEY_READ, KEY_WRITE, KEY_EXECUTE, KEY_ALL_ACCESS};
    std::vector<BYTE> privilege_storage(4096);
    DWORD privilege_bytes = static_cast<DWORD>(privilege_storage.size());
    ACCESS_MASK granted = 0;
    BOOL access_allowed = FALSE;
    SetLastError(ERROR_SUCCESS);
    const BOOL checked = AccessCheck(
        reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
        impersonation_token, desired, &mapping,
        reinterpret_cast<PPRIVILEGE_SET>(privilege_storage.data()),
        &privilege_bytes, &granted, &access_allowed);
    const DWORD error = checked ? ERROR_SUCCESS : GetLastError();
    return L"api=" + std::to_wstring(checked ? 1 : 0) +
        L";allowed=" + std::to_wstring(access_allowed ? 1 : 0) +
        L";granted=0x" + Hex(granted) + L";error=" + std::to_wstring(error);
}

// Read-only comparison of the AppContainer mapping registry DACLs against a
// supplied token. Keys are opened for KEY_READ only. AccessCheck evaluates the
// exact rights observed as denied in the ProcMon trace; no registry modification
// or permission change is attempted.
static std::wstring ProbeMappingWriteAccessForToken(HANDLE source_token,
    const std::wstring& package_sid) {
    HANDLE impersonation = nullptr;
    SetLastError(ERROR_SUCCESS);
    const BOOL duplicated = DuplicateTokenEx(source_token, TOKEN_QUERY, nullptr,
        SecurityImpersonation, TokenImpersonation, &impersonation);
    const DWORD duplicate_error = duplicated ? ERROR_SUCCESS : GetLastError();
    if (!duplicated) return L"duplicate-failed;win32=" + std::to_wstring(duplicate_error);
    HKEY current_user = nullptr;
    const LSTATUS current_user_status = RegOpenCurrentUser(KEY_READ, &current_user);
    if (current_user_status != ERROR_SUCCESS) {
        CloseHandle(impersonation);
        return L"current-user-open-failed;status=" + std::to_wstring(current_user_status);
    }
    const std::wstring mapping_path =
        L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppContainer\\Mappings";
    struct MappingRight {
        const wchar_t* name;
        ACCESS_MASK mask;
    };
    constexpr MappingRight rights[] = {
        {L"query-value", KEY_QUERY_VALUE},
        {L"set-value", KEY_SET_VALUE},
        {L"create-subkey", KEY_CREATE_SUB_KEY},
        {L"enumerate-subkeys", KEY_ENUMERATE_SUB_KEYS},
        {L"notify", KEY_NOTIFY},
        {L"delete", DELETE},
        {L"read-control", READ_CONTROL},
        {L"write-dac", WRITE_DAC},
        {L"write-owner", WRITE_OWNER}
    };
    const std::wstring paths[] = {
        L"root=" + mapping_path,
        L"profile=" + mapping_path + L"\\" + package_sid,
        L"children=" + mapping_path + L"\\" + package_sid + L"\\Children"
    };
    std::wstringstream output;
    bool first_path = true;
    for (const auto& named_path : paths) {
        const size_t separator = named_path.find(L'=');
        const std::wstring label = named_path.substr(0, separator);
        const std::wstring key_path = named_path.substr(separator + 1);
        HKEY key = nullptr;
        const LSTATUS open_status = RegOpenKeyExW(current_user, key_path.c_str(), 0,
            KEY_READ, &key);
        if (!first_path) output << L";";
        first_path = false;
        output << label << L"={";
        if (open_status != ERROR_SUCCESS) {
            output << L"open-read-failed;status=" << open_status << L"}";
            continue;
        }
        for (size_t i = 0; i < std::size(rights); ++i) {
            if (i) output << L",";
            output << rights[i].name << L"={" <<
                RegistryAccessCheckText(key, impersonation, rights[i].mask) << L"}";
        }
        output << L"}";
        RegCloseKey(key);
    }
    RegCloseKey(current_user);
    CloseHandle(impersonation);
    return output.str();
}

// ---------------------------------------------------------------- token snapshots
struct SidAttr {
    std::wstring sid;
    DWORD attrs = 0;
};
struct TokenFacts {
    bool valid = false;
    std::wstring user_sid;
    DWORD user_attrs = 0;
    std::vector<SidAttr> groups;
    std::vector<SidAttr> restricted;
    DWORD token_type = 0;
};
struct QueryResult {
    bool ok = false;
    DWORD gle = 0;
    DWORD returned = 0;
    std::vector<BYTE> data;
};
static QueryResult QueryToken(HANDLE token, int info_class) {
    QueryResult r;
    DWORD needed = 0;
    SetLastError(ERROR_SUCCESS);
    const BOOL sized = GetTokenInformation(token, static_cast<TOKEN_INFORMATION_CLASS>(info_class),
        nullptr, 0, &needed);
    const DWORD sizing_gle = sized ? ERROR_SUCCESS : GetLastError();
    if (sizing_gle != ERROR_INSUFFICIENT_BUFFER || needed == 0 || needed > 1048576) {
        r.gle = sizing_gle;
        return r;
    }
    r.data.assign(static_cast<size_t>(needed) + 16, 0);
    DWORD returned = 0;
    SetLastError(ERROR_SUCCESS);
    const BOOL got = GetTokenInformation(token, static_cast<TOKEN_INFORMATION_CLASS>(info_class),
        r.data.data(), needed, &returned);
    if (!got) {
        r.gle = GetLastError();
        r.data.clear();
        return r;
    }
    if (returned == 0 || returned > needed) {
        r.gle = ERROR_INVALID_DATA;
        r.data.clear();
        return r;
    }
    r.returned = returned;
    r.data.resize(returned);
    r.ok = true;
    return r;
}
static std::wstring QueryDwordText(HANDLE token, int info_class) {
    const QueryResult q = QueryToken(token, info_class);
    if (!q.ok) return L"unavailable;gle=" + std::to_wstring(q.gle);
    if (q.data.size() < sizeof(DWORD)) return L"unavailable;gle=" + std::to_wstring(ERROR_INVALID_DATA);
    DWORD value = 0;
    std::memcpy(&value, q.data.data(), sizeof(value));
    return std::to_wstring(value);
}
// Numeric TOKEN_INFORMATION_CLASS values for classes newer than the oldest supported SDK.
constexpr int kTokenIsAppContainer = 29;
constexpr int kTokenCapabilities = 30;
constexpr int kTokenAppContainerSid = 31;
constexpr int kTokenAppContainerNumber = 32;

static std::wstring ParseSidAttrArray(const QueryResult& q, const std::wstring& prefix,
    const wchar_t* item, std::vector<SidAttr>* sink, bool* parsed = nullptr) {
    std::wstringstream out;
    if (parsed) *parsed = false;
    if (!q.ok) {
        out << prefix << item << L"-list=unavailable;gle=" << q.gle << L"\n";
        return out.str();
    }
    const size_t header = offsetof(TOKEN_GROUPS, Groups);
    if (q.data.size() < header) {
        out << prefix << item << L"-list=truncated\n";
        return out.str();
    }
    const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(q.data.data());
    const size_t room = (q.data.size() - header) / sizeof(SID_AND_ATTRIBUTES);
    const size_t count = groups->GroupCount;
    if (count > room) {
        out << prefix << item << L"-list=truncated-array\n";
        return out.str();
    }
    std::vector<SidAttr> parsed_items;
    parsed_items.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const std::wstring sid = SidTextSafe(groups->Groups[i].Sid);
        if (sid == L"<invalid-sid>" || sid == L"<unconvertible-sid>") {
            out << prefix << item << L"-list=invalid-sid-at=" << i << L"\n";
            return out.str();
        }
        parsed_items.push_back({sid, groups->Groups[i].Attributes});
    }
    out << prefix << item << L"-count=" << count << L"\n";
    for (size_t i = 0; i < parsed_items.size(); ++i) {
        const auto& entry = parsed_items[i];
        out << prefix << item << L"[" << i << L"]=" << entry.sid << L";attrs=0x" << Hex(entry.attrs)
            << L";decoded=" << DecodeGroupAttributes(entry.attrs) << L"\n";
    }
    if (sink) *sink = std::move(parsed_items);
    if (parsed) *parsed = true;
    return out.str();
}

// Full, non-throwing snapshot. Every query is attempted independently; an unavailable query is
// recorded with its GetLastError, never silently skipped.
static std::wstring SnapshotToken(HANDLE token, const std::wstring& label, TokenFacts* facts) {
    std::wstringstream out;
    const std::wstring p = L"mx.snap[" + label + L"].";
    TokenFacts local;
    TokenFacts& f = facts ? *facts : local;
    f = TokenFacts();
    bool required_queries_complete = true;
    if (!token) {
        out << p << L"error=null-token\n";
        return out.str();
    }
    {
        const QueryResult q = QueryToken(token, TokenUser);
        if (q.ok && q.data.size() >= sizeof(TOKEN_USER)) {
            const auto* u = reinterpret_cast<const TOKEN_USER*>(q.data.data());
            f.user_sid = SidTextSafe(u->User.Sid);
            f.user_attrs = u->User.Attributes;
            if (f.user_sid == L"<invalid-sid>" || f.user_sid == L"<unconvertible-sid>") required_queries_complete = false;
            out << p << L"user=" << f.user_sid << L";attrs=0x" << Hex(f.user_attrs) << L"\n";
        } else {
            required_queries_complete = false;
            out << p << L"user=unavailable;gle=" << q.gle << L"\n";
        }
    }
    {
        const QueryResult q = QueryToken(token, TokenStatistics);
        if (q.ok && q.data.size() >= sizeof(TOKEN_STATISTICS)) {
            const auto* s = reinterpret_cast<const TOKEN_STATISTICS*>(q.data.data());
            f.token_type = static_cast<DWORD>(s->TokenType);
            out << p << L"type=" << (s->TokenType == TokenPrimary ? L"primary" : L"impersonation")
                << L";impersonation-level=" << static_cast<int>(s->ImpersonationLevel)
                << L";token-id=" << LuidText(s->TokenId)
                << L";authentication-id=" << LuidText(s->AuthenticationId)
                << L";modified-id=" << LuidText(s->ModifiedId)
                << L";group-count=" << s->GroupCount << L";privilege-count=" << s->PrivilegeCount << L"\n";
        } else {
            required_queries_complete = false;
            out << p << L"statistics=unavailable;gle=" << q.gle << L"\n";
        }
    }
    {
        const QueryResult q = QueryToken(token, TokenSessionId);
        if (q.ok && q.data.size() >= sizeof(DWORD)) {
            DWORD session_id = 0;
            std::memcpy(&session_id, q.data.data(), sizeof(session_id));
            out << p << L"session-id=" << session_id << L"\n";
        } else {
            required_queries_complete = false;
            out << p << L"session-id=unavailable;gle=" << q.gle << L"\n";
        }
    }
    {
        const QueryResult q = QueryToken(token, TokenIntegrityLevel);
        if (q.ok && q.data.size() >= sizeof(TOKEN_MANDATORY_LABEL)) {
            const auto* l = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(q.data.data());
            PSID sid = l->Label.Sid;
            if (sid && IsValidSid(sid)) {
                const UCHAR count = *GetSidSubAuthorityCount(sid);
                const DWORD rid = count ? *GetSidSubAuthority(sid, static_cast<DWORD>(count - 1)) : 0;
                const std::wstring integrity_sid = SidTextSafe(sid);
                if (integrity_sid == L"<invalid-sid>" || integrity_sid == L"<unconvertible-sid>") required_queries_complete = false;
                out << p << L"integrity-rid=" << rid << L";sid=" << integrity_sid << L"\n";
            } else {
                required_queries_complete = false;
                out << p << L"integrity=invalid-sid\n";
            }
        } else {
            required_queries_complete = false;
            out << p << L"integrity=unavailable;gle=" << q.gle << L"\n";
        }
    }
    {
        const QueryResult q = QueryToken(token, TokenOwner);
        if (q.ok && q.data.size() >= sizeof(TOKEN_OWNER))
            out << p << L"owner=" << SidTextSafe(reinterpret_cast<const TOKEN_OWNER*>(q.data.data())->Owner) << L"\n";
        else out << p << L"owner=unavailable;gle=" << q.gle << L"\n";
    }
    {
        const QueryResult q = QueryToken(token, TokenPrimaryGroup);
        if (q.ok && q.data.size() >= sizeof(TOKEN_PRIMARY_GROUP))
            out << p << L"primary-group=" << SidTextSafe(reinterpret_cast<const TOKEN_PRIMARY_GROUP*>(q.data.data())->PrimaryGroup) << L"\n";
        else out << p << L"primary-group=unavailable;gle=" << q.gle << L"\n";
    }
    {
        const QueryResult q = QueryToken(token, TokenSource);
        if (q.ok && q.data.size() >= sizeof(TOKEN_SOURCE)) {
            const auto* s = reinterpret_cast<const TOKEN_SOURCE*>(q.data.data());
            std::wstring name;
            for (int i = 0; i < 8 && s->SourceName[i]; ++i) name.push_back(static_cast<wchar_t>(static_cast<unsigned char>(s->SourceName[i])));
            out << p << L"source=" << Ascii(name) << L";source-luid=" << LuidText(s->SourceIdentifier) << L"\n";
        } else out << p << L"source=unavailable;gle=" << q.gle << L"\n";
    }
    {
        const QueryResult q = QueryToken(token, TokenOrigin);
        if (q.ok && q.data.size() >= sizeof(TOKEN_ORIGIN))
            out << p << L"origin-logon-session=" << LuidText(reinterpret_cast<const TOKEN_ORIGIN*>(q.data.data())->OriginatingLogonSession) << L"\n";
        else out << p << L"origin=unavailable;gle=" << q.gle << L"\n";
    }
    {
        const QueryResult q = QueryToken(token, TokenDefaultDacl);
        if (q.ok && q.data.size() >= sizeof(TOKEN_DEFAULT_DACL))
            out << p << L"default-dacl=" << DaclText(reinterpret_cast<const TOKEN_DEFAULT_DACL*>(q.data.data())->DefaultDacl) << L"\n";
        else out << p << L"default-dacl=unavailable;gle=" << q.gle << L"\n";
    }
    out << p << L"has-restrictions=" << QueryDwordText(token, TokenHasRestrictions) << L"\n";
    out << p << L"is-restricted-api=" << (IsTokenRestricted(token) ? L"1" : L"0") << L"\n";
    out << p << L"sandbox-inert=" << QueryDwordText(token, TokenSandBoxInert) << L"\n";
    out << p << L"elevation-type=" << QueryDwordText(token, TokenElevationType) << L"\n";
    out << p << L"ui-access=" << QueryDwordText(token, TokenUIAccess) << L"\n";
    // Additional documented token-policy fields: compare SCM-created and simulated restricted tokens.
    out << p << L"virtualization-allowed=" << QueryDwordText(token, 23) << L"\n";
    out << p << L"virtualization-enabled=" << QueryDwordText(token, 24) << L"\n";
    out << p << L"mandatory-policy=" << QueryDwordText(token, 27) << L"\n";
    out << p << L"is-restricted=" << QueryDwordText(token, 40) << L"\n";
    {
        const QueryResult q = QueryToken(token, TokenAccessInformation);
        if (q.ok && q.data.size() >= sizeof(TOKEN_ACCESS_INFORMATION))
            out << p << L"access-information-flags-raw=0x"
                << Hex(reinterpret_cast<const TOKEN_ACCESS_INFORMATION*>(q.data.data())->Flags)
                << L";(raw value, not interpreted)\n";
        else out << p << L"access-information=unavailable;gle=" << q.gle << L"\n";
    }
    out << p << L"appcontainer=" << QueryDwordText(token, kTokenIsAppContainer) << L"\n";
    {
        const QueryResult q = QueryToken(token, kTokenAppContainerSid);
        if (q.ok && q.data.size() >= sizeof(PSID)) {
            PSID sid = *reinterpret_cast<const PSID*>(q.data.data());
            out << p << L"appcontainer-sid=" << (sid ? SidTextSafe(sid) : std::wstring(L"none")) << L"\n";
        } else out << p << L"appcontainer-sid=unavailable;gle=" << q.gle << L"\n";
    }
    out << p << L"appcontainer-number=" << QueryDwordText(token, kTokenAppContainerNumber) << L"\n";
    out << ParseSidAttrArray(QueryToken(token, kTokenCapabilities), p, L"capability", nullptr);
    bool groups_complete = false;
    bool restricted_complete = false;
    out << ParseSidAttrArray(QueryToken(token, TokenGroups), p, L"group", &f.groups, &groups_complete);
    out << ParseSidAttrArray(QueryToken(token, TokenRestrictedSids), p, L"restricting-sid", &f.restricted, &restricted_complete);
    required_queries_complete = required_queries_complete && groups_complete && restricted_complete;
    {
        const QueryResult q = QueryToken(token, TokenPrivileges);
        if (q.ok && q.data.size() >= offsetof(TOKEN_PRIVILEGES, Privileges)) {
            const auto* priv = reinterpret_cast<const TOKEN_PRIVILEGES*>(q.data.data());
            const size_t room = (q.data.size() - offsetof(TOKEN_PRIVILEGES, Privileges)) / sizeof(LUID_AND_ATTRIBUTES);
            const size_t count = priv->PrivilegeCount;
            if (count > room) {
                required_queries_complete = false;
                out << p << L"privileges=truncated-array;declared=" << count << L";available=" << room << L"\n";
            }
            const size_t safe_count = count <= room ? count : room;
            out << p << L"privilege-count-listed=" << safe_count << L"\n";
            for (size_t i = 0; i < safe_count; ++i) {
                wchar_t name[128] = {};
                DWORD name_len = 127;
                LUID luid = priv->Privileges[i].Luid;
                const DWORD attrs = priv->Privileges[i].Attributes;
                const std::wstring shown = LookupPrivilegeNameW(nullptr, &luid, name, &name_len)
                    ? Ascii(name) : std::wstring(L"<unknown-privilege>");
                out << p << L"privilege[" << i << L"]=" << shown << L";attrs=0x" << Hex(attrs)
                    << L";state=" << ((attrs & SE_PRIVILEGE_ENABLED) ? L"enabled" : L"disabled")
                    << ((attrs & SE_PRIVILEGE_ENABLED_BY_DEFAULT) ? L"+default" : L"")
                    << ((attrs & SE_PRIVILEGE_REMOVED) ? L"+removed" : L"") << L"\n";
            }
        } else {
            required_queries_complete = false;
            out << p << L"privileges=unavailable;gle=" << q.gle << L"\n";
        }
    }
    f.valid = required_queries_complete && !f.user_sid.empty();
    out << p << L"snapshot-complete=" << (f.valid ? L"1" : L"0") << L"\n";
    return out.str();
}

// ---------------------------------------------------------------- SID bytes and recipes
static std::vector<BYTE> SidBytes(const std::wstring& text) {
    PSID raw = nullptr;
    Check(ConvertStringSidToSidW(text.c_str(), &raw), "ConvertStringSidToSidW(token matrix recipe)");
    std::vector<BYTE> bytes;
    if (raw && IsValidSid(raw)) {
        const DWORD length = GetLengthSid(raw);
        bytes.assign(static_cast<BYTE*>(raw), static_cast<BYTE*>(raw) + length);
    }
    if (raw) LocalFree(raw);
    if (bytes.empty()) throw std::runtime_error("token matrix recipe SID is invalid: " + ToNarrow(text));
    return bytes;
}
static bool SameSid(const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; }
static bool ListHas(const std::vector<std::wstring>& list, const std::wstring& sid) {
    for (const auto& item : list) if (SameSid(item, sid)) return true;
    return false;
}
static bool EnabledForFirstCheck(const TokenFacts& f, const std::wstring& sid) {
    if (SameSid(f.user_sid, sid) && (f.user_attrs & SE_GROUP_USE_FOR_DENY_ONLY) == 0) return true;
    for (const auto& g : f.groups)
        if (SameSid(g.sid, sid) && (g.attrs & SE_GROUP_ENABLED) != 0 && (g.attrs & SE_GROUP_USE_FOR_DENY_ONLY) == 0)
            return true;
    return false;
}
static bool InRestrictingList(const TokenFacts& f, const std::wstring& sid) {
    for (const auto& r : f.restricted) if (SameSid(r.sid, sid)) return true;
    return false;
}

// ---------------------------------------------------------------- behavioral self-test (files only)
// Documented semantics: a write-restricted token must pass a second access check, against its
// restricting SIDs, for write access only. This verifies that each derived token BEHAVES as its
// recorded lists predict on probe-owned files. It does not cover registry, kernel, ALPC or
// object-manager objects, and it is not evidence about AppContainer creation.
struct SelfTestFile {
    std::wstring principal;
    std::wstring path;
    bool read_test = false;
};
static std::vector<SelfTestFile> CreateSelfTestFiles(const std::wstring& directory,
    const std::vector<std::wstring>& principals, const std::wstring& read_principal) {
    Check(CreateDirectoryW(directory.c_str(), nullptr), "CreateDirectoryW(token matrix self-test directory)");
    std::vector<SelfTestFile> files;
    auto make = [&](const std::wstring& principal, bool read_test, size_t index) {
        SelfTestFile file;
        file.principal = principal;
        file.read_test = read_test;
        file.path = directory + L"\\st" + std::to_wstring(index) + (read_test ? L"_read.bin" : L"_write.bin");
        HANDLE h = CreateFileW(file.path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        Check(h != INVALID_HANDLE_VALUE, "CreateFileW(token matrix self-test file)");
        CloseHandle(h);
        const std::wstring sddl = std::wstring(L"D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;") +
            (read_test ? L"0x120089" : L"0x120116") + L";;;" + principal + L")";
        ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
        Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1,
            &descriptor.value, nullptr), "ConvertStringSecurityDescriptorToSecurityDescriptorW(self-test file)");
        Check(SetFileSecurityW(file.path.c_str(), DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
            descriptor.value), "SetFileSecurityW(self-test file)");
        files.push_back(file);
    };
    size_t index = 0;
    for (const auto& principal : principals) make(principal, false, index++);
    make(read_principal, true, index++);
    return files;
}
struct ImpersonationGuard {
    bool active = false;
    bool RevertChecked() noexcept {
        if (!active) return true;
        if (!RevertToSelf()) return false;
        active = false;
        return true;
    }
    ~ImpersonationGuard() { if (active) RevertToSelf(); }
};
// Returns report text; *mismatches counts observed-vs-predicted differences; *ran=false if the
// token could not be impersonated.
static std::wstring RunSelfTest(HANDLE primary_token, const TokenFacts& facts, const std::wstring& label,
    const std::vector<SelfTestFile>& files, int* mismatches, bool* ran) {
    std::wstringstream out;
    *mismatches = 0;
    *ran = false;
    const std::wstring p = L"mx.selftest[" + label + L"].";
    ScopedTokenHandle impersonation;
    SetLastError(ERROR_SUCCESS);
    const BOOL duplicated = DuplicateTokenEx(primary_token, MAXIMUM_ALLOWED, nullptr, SecurityImpersonation,
        TokenImpersonation, &impersonation.value);
    const DWORD dup_gle = duplicated ? ERROR_SUCCESS : GetLastError();
    if (!duplicated) {
        out << p << L"skipped;DuplicateTokenEx(impersonation) gle=" << dup_gle << L"\n";
        return out.str();
    }
    struct Result { std::wstring principal; bool read_test; bool predicted; bool observed; DWORD gle; };
    std::vector<Result> results;
    {
        SetLastError(ERROR_SUCCESS);
        const BOOL set = SetThreadToken(nullptr, impersonation.value);
        const DWORD set_gle = set ? ERROR_SUCCESS : GetLastError();
        if (!set) {
            out << p << L"skipped;SetThreadToken gle=" << set_gle << L"\n";
            return out.str();
        }
        ImpersonationGuard guard;
        guard.active = true;
        for (const auto& file : files) {
            const bool first = EnabledForFirstCheck(facts, file.principal);
            const bool second = file.read_test ? true : (facts.restricted.empty() || InRestrictingList(facts, file.principal));
            const bool predicted = first && second;
            SetLastError(ERROR_SUCCESS);
            HANDLE h = CreateFileW(file.path.c_str(), file.read_test ? FILE_READ_DATA : FILE_WRITE_DATA,
                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            const DWORD gle = (h == INVALID_HANDLE_VALUE) ? GetLastError() : ERROR_SUCCESS;
            const bool observed = (h != INVALID_HANDLE_VALUE);
            if (observed) CloseHandle(h);
            results.push_back({file.principal, file.read_test, predicted, observed, gle});
        }
        if (!guard.RevertChecked()) {
            const DWORD revert_gle = GetLastError();
            out << p << L"fatal;RevertToSelf gle=" << revert_gle << L"\n";
            throw std::runtime_error("RevertToSelf failed after token-matrix file self-test with Win32 error " + std::to_string(revert_gle));
        }
    }
    *ran = true;
    for (const auto& r : results) {
        const bool match = (r.predicted == r.observed);
        if (!match) ++*mismatches;
        out << p << (r.read_test ? L"read-" : L"write-") << r.principal << L"=predicted:" << (r.predicted ? L"allow" : L"deny")
            << L";observed:" << (r.observed ? L"allow" : L"deny") << L";gle=" << r.gle
            << L";" << (match ? L"match" : L"MISMATCH") << L"\n";
    }
    out << p << L"result=" << (*mismatches == 0 ? L"semantics-verified" : L"semantics-mismatch") << L"\n";
    return out.str();
}

// ---------------------------------------------------------------- launching the fixture
struct PhaseContext {
    wchar_t phase = L'?';
    std::wstring service_sid;
    std::wstring logon_sid;
    std::wstring package_sid_text;
    PSID package_sid = nullptr;
    std::wstring root;
    std::wstring desktop_name;
    std::wstring fixture;
    std::wstring cwd;
};
struct LaunchOutcome {
    std::wstring api;
    bool appcontainer = false;
    bool attempted = false;
    BOOL create_ok = FALSE;
    DWORD create_gle = 0;
    bool child_token_ok = false;
    DWORD child_token_gle = 0;
    bool child_token_snapshot_valid = false;
    DWORD resume_ret = 0xFFFFFFFFu;
    DWORD resume_gle = 0;
    bool timed_out = false;
    BOOL exit_ok = FALSE;
    DWORD exit_code = 0;
    DWORD exit_gle = 0;
    bool marker_present = false;
    wchar_t stage = L'-';   // '-' = launch and required snapshot complete; P/C/A = failure stage; D = snapshot incomplete
    std::wstring text;      // compact human text for the summary
};
struct AttributeListCleanup {
    LPPROC_THREAD_ATTRIBUTE_LIST value = nullptr;
    ~AttributeListCleanup() { if (value) DeleteProcThreadAttributeList(value); }
};
struct ChildProcessGuard {
    PROCESS_INFORMATION& info;
    bool finished = false;
    explicit ChildProcessGuard(PROCESS_INFORMATION& pi) : info(pi) {}
    ~ChildProcessGuard() {
        if (info.hProcess && !finished) TerminateProcess(info.hProcess, ERROR_PROCESS_ABORTED);
        if (info.hThread) CloseHandle(info.hThread);
        if (info.hProcess) CloseHandle(info.hProcess);
    }
};
static std::wstring ExitText(DWORD code) { return L"0x" + Hex(code, 8); }

// token == nullptr  -> CreateProcessW from the service's own token (the authoritative call shape).
// token != nullptr  -> documented CreateProcessAsUserW with that primary token.
// appcontainer      -> add PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES (zero capabilities).
// Return value and GetLastError are captured on the statement immediately after the call.
static LaunchOutcome LaunchFixture(HANDLE token, bool appcontainer, const PhaseContext& ctx,
    const std::wstring& case_id, const std::wstring& label) {
    LaunchOutcome o;
    o.appcontainer = appcontainer;
    o.attempted = true;
    o.api = token ? L"CreateProcessAsUserW" : L"CreateProcessW";
    const std::wstring tag = appcontainer ? L"ac" : L"ord";
    const std::wstring marker = ctx.root + L"\\m_" + case_id + L"_" + tag + L".bin";
    SetLastError(ERROR_SUCCESS);
    if (!DeleteFileW(marker.c_str())) {
        const DWORD delete_gle = GetLastError();
        if (delete_gle != ERROR_FILE_NOT_FOUND && delete_gle != ERROR_PATH_NOT_FOUND)
            throw std::runtime_error("DeleteFileW(stale token-matrix marker) failed with Win32 error " + std::to_string(delete_gle));
    }
    if (GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES)
        throw std::runtime_error("stale token-matrix marker still exists after deletion attempt");
    const std::wstring command = L"\"" + ctx.fixture + L"\" --write-staging-marker \"" + marker + L"\"";
    std::vector<wchar_t> mutable_command(command.begin(), command.end());
    mutable_command.push_back(L'\0');

    SECURITY_CAPABILITIES security{};
    security.AppContainerSid = ctx.package_sid;
    security.Capabilities = nullptr;
    security.CapabilityCount = 0;
    std::vector<BYTE> attribute_storage;
    LPPROC_THREAD_ATTRIBUTE_LIST attribute_list = nullptr;
    AttributeListCleanup attribute_cleanup;
    if (appcontainer) {
        SIZE_T bytes = 0;
        SetLastError(ERROR_SUCCESS);
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bytes == 0)
            throw std::runtime_error("InitializeProcThreadAttributeList sizing failed (token matrix)");
        attribute_storage.assign(bytes, 0);
        attribute_list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attribute_storage.data());
        Check(InitializeProcThreadAttributeList(attribute_list, 1, 0, &bytes),
            "InitializeProcThreadAttributeList(token matrix)");
        attribute_cleanup.value = attribute_list;
        Check(UpdateProcThreadAttribute(attribute_list, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,
            &security, sizeof(security), nullptr, nullptr),
            "UpdateProcThreadAttribute(SECURITY_CAPABILITIES, token matrix)");
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = appcontainer ? static_cast<DWORD>(sizeof(STARTUPINFOEXW)) : static_cast<DWORD>(sizeof(STARTUPINFOW));
    startup.StartupInfo.lpDesktop = const_cast<LPWSTR>(ctx.desktop_name.c_str());
    startup.lpAttributeList = attribute_list;
    const DWORD flags = CREATE_SUSPENDED | (appcontainer ? EXTENDED_STARTUPINFO_PRESENT : 0);
    PROCESS_INFORMATION pi{};
    BOOL created = FALSE;
    SetLastError(ERROR_SUCCESS);
    if (token)
        created = CreateProcessAsUserW(token, nullptr, mutable_command.data(), nullptr, nullptr, FALSE, flags,
            nullptr, ctx.cwd.c_str(), &startup.StartupInfo, &pi);
    else
        created = CreateProcessW(nullptr, mutable_command.data(), nullptr, nullptr, FALSE, flags,
            nullptr, ctx.cwd.c_str(), &startup.StartupInfo, &pi);
    const DWORD create_gle = created ? ERROR_SUCCESS : GetLastError();
    o.create_ok = created;
    o.create_gle = create_gle;
    if (!created) {
        o.stage = L'P';
        o.text = L"P-FAIL " + o.api + L" gle=" + std::to_wstring(create_gle);
        return o;
    }
    ChildProcessGuard guard(pi);

    // Child token while still suspended (before any child code runs).
    ScopedTokenHandle child_token;
    SetLastError(ERROR_SUCCESS);
    const BOOL opened = OpenProcessToken(pi.hProcess, TOKEN_QUERY, &child_token.value);
    o.child_token_gle = opened ? ERROR_SUCCESS : GetLastError();
    o.child_token_ok = opened != FALSE;
    if (opened) {
        TokenFacts child_facts;
        ReportText(SnapshotToken(child_token.value, label + L":child-" + tag + L"-suspended", &child_facts));
        o.child_token_snapshot_valid = child_facts.valid;
        child_token.CloseChecked("CloseHandle(token matrix child token)");
    } else {
        ReportText(L"mx.snap[" + label + L":child-" + tag + L"-suspended].error=OpenProcessToken gle=" +
            std::to_wstring(o.child_token_gle));
    }

    SetLastError(ERROR_SUCCESS);
    o.resume_ret = ResumeThread(pi.hThread);
    o.resume_gle = (o.resume_ret == 0xFFFFFFFFu) ? GetLastError() : ERROR_SUCCESS;
    if (o.resume_ret == 0xFFFFFFFFu) {
        o.stage = L'C';
        o.text = L"C-FAIL ResumeThread gle=" + std::to_wstring(o.resume_gle);
        return o;
    }
    const DWORD wait = WaitForSingleObject(pi.hProcess, 5000);
    if (wait == WAIT_TIMEOUT) {
        o.timed_out = true;
        TerminateProcess(pi.hProcess, ERROR_PROCESS_ABORTED);
        WaitForSingleObject(pi.hProcess, 2000);
    } else if (wait == WAIT_FAILED) {
        const DWORD wait_gle = GetLastError();
        TerminateProcess(pi.hProcess, ERROR_PROCESS_ABORTED);
        WaitForSingleObject(pi.hProcess, 2000);
        o.stage = L'C';
        o.text = L"C-FAIL WaitForSingleObject gle=" + std::to_wstring(wait_gle);
        return o;
    } else if (wait != WAIT_OBJECT_0) {
        o.stage = L'C';
        o.text = L"C-FAIL WaitForSingleObject unexpected result=" + std::to_wstring(wait);
        return o;
    }
    SetLastError(ERROR_SUCCESS);
    DWORD code = 0;
    o.exit_ok = GetExitCodeProcess(pi.hProcess, &code);
    o.exit_gle = o.exit_ok ? ERROR_SUCCESS : GetLastError();
    o.exit_code = code;
    guard.finished = true;
    o.marker_present = GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES;
    DeleteFileW(marker.c_str());

    if (o.timed_out) {
        o.stage = L'C';
        o.text = L"C-FAIL child did not exit within 5s";
    } else if (!o.exit_ok) {
        o.stage = L'C';
        o.text = L"C-FAIL GetExitCodeProcess gle=" + std::to_wstring(o.exit_gle);
    } else if (o.exit_code == 0 && o.marker_present) {
        if (o.child_token_snapshot_valid) {
            o.stage = L'-';
            o.text = L"OK exit=0 marker-written; child-token-snapshot-complete";
        } else {
            o.stage = L'D';
            o.text = L"D-INCOMPLETE exit=0 marker-written; child-token-snapshot-incomplete";
        }
    } else if (o.exit_code == 0) {
        o.stage = L'A';
        o.text = L"A-FAIL exit=0 but marker missing";
    } else if (o.exit_code >= 0xC0000000u) {
        o.stage = L'C';
        o.text = L"C-FAIL child exit status " + ExitText(o.exit_code) + L" (startup failure)";
    } else {
        o.stage = L'A';
        o.text = L"A-FAIL fixture exit=" + std::to_wstring(o.exit_code) + L" (child started; fixture-level failure)";
    }
    return o;
}
static std::wstring LaunchDetail(const LaunchOutcome& o) {
    std::wstring s = o.api + L":created=" + (o.create_ok ? L"1" : L"0") + L",gle=" + std::to_wstring(o.create_gle);
    if (o.create_ok) {
        s += L",child-token=" + std::wstring(o.child_token_ok ? L"1" : L"0") + L"/gle=" + std::to_wstring(o.child_token_gle);
        s += L",child-token-snapshot=" + std::wstring(o.child_token_snapshot_valid ? L"complete" : L"incomplete");
        s += L",resume=" + std::to_wstring(o.resume_ret) + L"/gle=" + std::to_wstring(o.resume_gle);
        s += L",timeout=" + std::wstring(o.timed_out ? L"1" : L"0");
        s += L",exit=" + ExitText(o.exit_code) + L"/gle=" + std::to_wstring(o.exit_gle);
        s += L",marker=" + std::wstring(o.marker_present ? L"1" : L"0");
    }
    return s;
}

// ---------------------------------------------------------------- one case
struct CaseSpec {
    std::wstring id;
    std::wstring kind;     // CONTROL | SIMULATED-DIAGNOSTIC | AUTHORITATIVE-SCM-TOKEN
    std::wstring recipe;
    bool direct = false;          // CreateProcessW from the service's own token
    bool duplicate_only = false;  // DuplicateTokenEx primary copy
    bool disable_group_after_duplicate = false; // Duplicate then disable one normal group
    bool restricted_api = false;  // CreateRestrictedToken
    bool write_restricted = false;
    std::vector<std::wstring> disable_sids;
    std::vector<std::wstring> restrict_sids;
};
struct CaseResult {
    wchar_t phase = L'?';
    std::wstring id, kind, recipe;
    bool t_ok = true;
    std::wstring t_text = L"n/a";
    LaunchOutcome ac, ord;
    bool launched = false;
    std::wstring selftest_text = L"not-run";
};
static std::wstring SummaryLine(const CaseResult& r) {
    return L"mxsum|" + std::wstring(1, r.phase) + L"|" + r.id + L"|" + r.kind + L"|" + Ascii(r.recipe) + L"|" +
        Ascii(r.t_text) + L"|" + (r.launched ? std::wstring(1, r.ac.stage) : std::wstring(L"x")) + L"|" +
        Ascii(r.launched ? r.ac.text : std::wstring(L"not launched")) + L"|" +
        (r.launched ? std::wstring(1, r.ord.stage) : std::wstring(L"x")) + L"|" +
        Ascii(r.launched ? r.ord.text : std::wstring(L"not launched")) + L"|" + Ascii(r.selftest_text);
}
static CaseResult RunCase(HANDLE source, DWORD source_gle, const CaseSpec& spec, const PhaseContext& ctx,
    const std::vector<SelfTestFile>& files) {
    CaseResult r;
    r.phase = ctx.phase;
    r.id = spec.id;
    r.kind = spec.kind;
    r.recipe = spec.recipe;
    const std::wstring label = std::wstring(1, ctx.phase) + L":" + spec.id;
    ReportText(L"mx.case[" + label + L"].begin;kind=" + spec.kind + L";recipe=" + Ascii(spec.recipe));
    ReportText(L"mx.case[" + label + L"].service-sid=" + ctx.service_sid + L";logon-sid=" + ctx.logon_sid +
        L";package-sid=" + ctx.package_sid_text);

    TokenFacts source_facts, derived_facts;
    HANDLE derived = nullptr;
    struct HandleCloser { HANDLE& h; ~HandleCloser() { if (h) CloseHandle(h); } } derived_closer{derived};
    HANDLE query_only = nullptr;
    struct QueryCloser { HANDLE& h; ~QueryCloser() { if (h) CloseHandle(h); } } query_closer{query_only};

    HANDLE snapshot_source = source;
    if (!snapshot_source) {
        SetLastError(ERROR_SUCCESS);
        const BOOL ok = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &query_only);
        const DWORD gle = ok ? ERROR_SUCCESS : GetLastError();
        if (!ok) ReportText(L"mx.case[" + label + L"].query-token-open-gle=" + std::to_wstring(gle));
        snapshot_source = query_only;
    }
    if (spec.direct) {
        ReportText(SnapshotToken(snapshot_source, label + L":source-unchanged", &source_facts));
        if (!source_facts.valid) {
            r.t_ok = false;
            r.t_text = L"T-INCOMPLETE direct source-token snapshot";
            ReportText(L"mx.case[" + label + L"].stageT=" + r.t_text);
            return r;
        }
        r.t_text = L"none (direct launch from the service's own token)";
        derived_facts = source_facts;
    } else {
        ReportText(SnapshotToken(snapshot_source, label + L":source-before", &source_facts));
        if (!source_facts.valid) {
            r.t_ok = false;
            r.t_text = L"T-INCOMPLETE source-token snapshot";
            ReportText(L"mx.case[" + label + L"].stageT=" + r.t_text);
            return r;
        }
        if (!source) {
            r.t_ok = false;
            r.t_text = L"T-FAIL source token handle unavailable; OpenProcessToken gle=" + std::to_wstring(source_gle);
            ReportText(L"mx.case[" + label + L"].stageT=" + r.t_text);
            return r;
        }
        std::vector<std::vector<BYTE>> disabled_sid_storage;
        disabled_sid_storage.reserve(spec.disable_sids.size());
        for (const auto& text : spec.disable_sids) disabled_sid_storage.push_back(SidBytes(text));
        std::vector<SID_AND_ATTRIBUTES> disabled_groups(disabled_sid_storage.size());
        std::wstring disabled_requested;
        for (size_t i = 0; i < disabled_sid_storage.size(); ++i) {
            disabled_groups[i].Sid = reinterpret_cast<PSID>(disabled_sid_storage[i].data());
            disabled_groups[i].Attributes = 0;
            disabled_requested += (i ? L"," : L"") + spec.disable_sids[i] + L"(attrs=0)";
        }
        std::vector<std::vector<BYTE>> sid_storage;
        sid_storage.reserve(spec.restrict_sids.size());
        for (const auto& text : spec.restrict_sids) sid_storage.push_back(SidBytes(text));
        std::vector<SID_AND_ATTRIBUTES> sids(sid_storage.size());
        std::wstring requested;
        for (size_t i = 0; i < sid_storage.size(); ++i) {
            sids[i].Sid = reinterpret_cast<PSID>(sid_storage[i].data());
            sids[i].Attributes = 0;
            requested += (i ? L"," : L"") + spec.restrict_sids[i] + L"(attrs=0)";
        }
        const DWORD api_flags = spec.write_restricted ? WRITE_RESTRICTED : 0;
        std::wstring api_text;
        if (spec.disable_group_after_duplicate)
            api_text = L"DuplicateTokenEx(TOKEN_ADJUST_GROUPS)+AdjustTokenGroups(disable " +
                (spec.disable_sids.empty() ? std::wstring(L"<missing-SID>") : spec.disable_sids[0]) + L")";
        else if (spec.duplicate_only)
            api_text = L"DuplicateTokenEx(MAXIMUM_ALLOWED,SecurityImpersonation,TokenPrimary)";
        else
            api_text = L"CreateRestrictedToken(flags=0x" + Hex(api_flags) +
                L",disable-groups=" + std::to_wstring(disabled_groups.size()) +
                L",restricting-sids=" + std::to_wstring(sid_storage.size()) + L")";
        ReportText(L"mx.case[" + label + L"].stageT.api=" + api_text);
        ReportText(L"mx.case[" + label + L"].stageT.disable-groups-requested=" +
            (disabled_requested.empty() ? std::wstring(L"none") : disabled_requested));
        ReportText(L"mx.case[" + label + L"].stageT.restricting-list-requested=" + (requested.empty() ? std::wstring(L"none") : requested));
        BOOL ok = FALSE;
        SetLastError(ERROR_SUCCESS);
        if (spec.disable_group_after_duplicate) {
            // AdjustTokenGroups operates on an impersonation token. Do not attempt
            // to mutate a primary-token duplicate: create a disposable impersonation
            // duplicate, adjust only the requested group on that copy, then create a
            // primary duplicate for downstream diagnostic probes. This experiment
            // compares S-1-5-33 with a separate ordinary-group control; neither
            // disposable token can modify the SCM source token.
            HANDLE adjustable_impersonation = nullptr;
            const DWORD adjust_access = TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ADJUST_GROUPS;
            ok = DuplicateTokenEx(source, adjust_access, nullptr,
                SecurityImpersonation, TokenImpersonation, &adjustable_impersonation);
            DWORD adjust_gle = ok ? ERROR_SUCCESS : GetLastError();
            BOOL adjusted = FALSE;
            if (ok) {
                TOKEN_TYPE observed_type = static_cast<TOKEN_TYPE>(0);
                DWORD returned = 0;
                const BOOL type_query = GetTokenInformation(
                    adjustable_impersonation, TokenType, &observed_type,
                    sizeof(observed_type), &returned);
                ReportText(L"mx.case[" + label + L"].stageT.impersonation-copy.type-query=" +
                    std::wstring(type_query ? L"ok" : L"failed") + L";type=" +
                    std::to_wstring(static_cast<DWORD>(observed_type)) +
                    L";gle=" + std::to_wstring(type_query ? ERROR_SUCCESS : GetLastError()));
                SECURITY_IMPERSONATION_LEVEL observed_level = SecurityAnonymous;
                returned = 0;
                const BOOL level_query = GetTokenInformation(
                    adjustable_impersonation, TokenImpersonationLevel, &observed_level,
                    sizeof(observed_level), &returned);
                ReportText(L"mx.case[" + label + L"].stageT.impersonation-copy.level-query=" +
                    std::wstring(level_query ? L"ok" : L"failed") + L";level=" +
                    std::to_wstring(static_cast<DWORD>(observed_level)) +
                    L";gle=" + std::to_wstring(level_query ? ERROR_SUCCESS : GetLastError()));
                // On the service-SID case, test an unchanged impersonation duplicate
                // before AdjustTokenGroups. This isolates token type from any group
                // mutation: same SCM source token and same LocalService caller, but
                // a disposable SecurityImpersonation handle with its original groups
                // and restricting SIDs intact.
                if (spec.id == L"R-adjust-service-sid-group") {
                    HANDLE unchanged_impersonation = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL unchanged_duplicated = DuplicateTokenEx(
                        source, MAXIMUM_ALLOWED, nullptr, SecurityImpersonation,
                        TokenImpersonation, &unchanged_impersonation);
                    const DWORD unchanged_duplicate_error =
                        unchanged_duplicated ? ERROR_SUCCESS : GetLastError();
                    ReportText(L"mx.case[" + label + L"].unchanged-impersonation-duplicate=" +
                        std::wstring(unchanged_duplicated ? L"success" : L"failed") +
                        L";win32=" + std::to_wstring(unchanged_duplicate_error));
                    if (unchanged_duplicated) {
                        TokenFacts unchanged_facts;
                        ReportText(SnapshotToken(unchanged_impersonation,
                            label + L":unchanged-impersonation", &unchanged_facts));
                        using CreateAppContainerTokenFunction = BOOL (WINAPI*)(
                            HANDLE, PSECURITY_CAPABILITIES, PHANDLE);
                        HMODULE unchanged_kernelbase = GetModuleHandleW(L"kernelbase.dll");
                        auto unchanged_create = unchanged_kernelbase
                            ? reinterpret_cast<CreateAppContainerTokenFunction>(
                                GetProcAddress(unchanged_kernelbase, "CreateAppContainerToken"))
                            : nullptr;
                        if (!unchanged_create) {
                            ReportText(L"mx.case[" + label +
                                L"].create-appcontainer-token-unchanged-impersonation=export-missing");
                        } else {
                            SECURITY_CAPABILITIES unchanged_security{};
                            unchanged_security.AppContainerSid = ctx.package_sid;
                            HANDLE unchanged_appcontainer = nullptr;
                            SetLastError(ERROR_SUCCESS);
                            const BOOL unchanged_created = unchanged_create(
                                unchanged_impersonation, &unchanged_security,
                                &unchanged_appcontainer);
                            const DWORD unchanged_create_error =
                                unchanged_created ? ERROR_SUCCESS : GetLastError();
                            DWORD unchanged_is_appcontainer = 0;
                            DWORD unchanged_returned = 0;
                            SetLastError(ERROR_SUCCESS);
                            const BOOL unchanged_query_ok =
                                unchanged_created && unchanged_appcontainer &&
                                GetTokenInformation(unchanged_appcontainer,
                                    TokenIsAppContainer, &unchanged_is_appcontainer,
                                    sizeof(unchanged_is_appcontainer), &unchanged_returned);
                            const DWORD unchanged_query_error =
                                unchanged_query_ok ? ERROR_SUCCESS : GetLastError();
                            ReportText(L"mx.case[" + label +
                                L"].create-appcontainer-token-unchanged-impersonation=" +
                                std::wstring(unchanged_created ? L"success" : L"failed") +
                                L";win32=" + std::to_wstring(unchanged_create_error) +
                                L";is-appcontainer=" +
                                std::to_wstring(unchanged_query_ok && unchanged_is_appcontainer ? 1 : 0) +
                                L";query-win32=" + std::to_wstring(unchanged_query_error));
                            if (unchanged_appcontainer && !CloseHandle(unchanged_appcontainer))
                                throw std::runtime_error(
                                    "CloseHandle(unchanged-impersonation AppContainer result) failed with Win32 error " +
                                    std::to_string(GetLastError()));
                        }
                        if (!CloseHandle(unchanged_impersonation))
                            throw std::runtime_error(
                                "CloseHandle(unchanged impersonation duplicate) failed with Win32 error " +
                                std::to_string(GetLastError()));
                    }
                }
                struct OneGroupState { DWORD GroupCount; SID_AND_ATTRIBUTES Groups[1]; } state{};
                state.GroupCount = 1;
                state.Groups[0].Sid = reinterpret_cast<PSID>(disabled_sid_storage[0].data());
                state.Groups[0].Attributes = 0; // disable only the requested ordinary group; keep restricting SIDs intact
                SetLastError(ERROR_SUCCESS);
                adjusted = AdjustTokenGroups(adjustable_impersonation, FALSE,
                    reinterpret_cast<PTOKEN_GROUPS>(&state), sizeof(state), nullptr, nullptr);
                adjust_gle = adjusted ? ERROR_SUCCESS : GetLastError();
            }
            ReportText(L"mx.case[" + label + L"].stageT.adjust-groups=" +
                std::wstring(adjusted ? L"success" : L"failed") + L";gle=" + std::to_wstring(adjust_gle));
            if (adjusted) {
                // Probe the documented source-handle shape before converting the
                // adjusted impersonation duplicate into a primary token. This keeps
                // the caller (the disposable LocalService matrix process), package
                // SID, and adjusted group composition constant while isolating the
                // source token type passed to the undocumented helper.
                using CreateAppContainerTokenFunction = BOOL (WINAPI*)(
                    HANDLE, PSECURITY_CAPABILITIES, PHANDLE);
                HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
                auto create_appcontainer_token = kernelbase
                    ? reinterpret_cast<CreateAppContainerTokenFunction>(
                        GetProcAddress(kernelbase, "CreateAppContainerToken"))
                    : nullptr;
                if (!create_appcontainer_token) {
                    ReportText(L"mx.case[" + label + L"].create-appcontainer-token-adjusted-impersonation=export-missing");
                } else {
                    SECURITY_CAPABILITIES security{};
                    security.AppContainerSid = ctx.package_sid;
                    HANDLE appcontainer_token = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL created = create_appcontainer_token(
                        adjustable_impersonation, &security, &appcontainer_token);
                    const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
                    DWORD is_appcontainer = 0;
                    DWORD returned = 0;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL query_ok = created && appcontainer_token &&
                        GetTokenInformation(appcontainer_token, TokenIsAppContainer,
                            &is_appcontainer, sizeof(is_appcontainer), &returned);
                    const DWORD query_error = query_ok ? ERROR_SUCCESS : GetLastError();
                    ReportText(L"mx.case[" + label + L"].create-appcontainer-token-adjusted-impersonation=" +
                        std::wstring(created ? L"success" : L"failed") +
                        L";win32=" + std::to_wstring(create_error) +
                        L";is-appcontainer=" +
                        std::to_wstring(query_ok && is_appcontainer ? 1 : 0) +
                        L";query-win32=" + std::to_wstring(query_error));
                    if (appcontainer_token && !CloseHandle(appcontainer_token))
                        throw std::runtime_error("CloseHandle(adjusted-impersonation CreateAppContainerToken result) failed with Win32 error " +
                            std::to_string(GetLastError()));
                }
                const DWORD primary_access = TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY;
                ok = DuplicateTokenEx(adjustable_impersonation, primary_access, nullptr,
                    SecurityImpersonation, TokenPrimary, &derived);
            } else {
                ok = FALSE;
                SetLastError(adjust_gle);
            }
            const DWORD final_gle = ok ? ERROR_SUCCESS : GetLastError();
            if (adjustable_impersonation && !CloseHandle(adjustable_impersonation)) {
                const DWORD close_gle = GetLastError();
                if (derived) { CloseHandle(derived); derived = nullptr; }
                ok = FALSE;
                SetLastError(close_gle);
            } else if (!ok) {
                SetLastError(final_gle);
            }
        } else if (spec.duplicate_only) {
            ok = DuplicateTokenEx(source, MAXIMUM_ALLOWED, nullptr, SecurityImpersonation, TokenPrimary, &derived);
        } else {
            ok = CreateRestrictedToken(source, api_flags,
                static_cast<DWORD>(disabled_groups.size()), disabled_groups.empty() ? nullptr : disabled_groups.data(),
                0, nullptr, static_cast<DWORD>(sids.size()), sids.empty() ? nullptr : sids.data(), &derived);
        }
        const DWORD gle = ok ? ERROR_SUCCESS : GetLastError();
        r.t_text = ok ? L"T-OK " + api_text : L"T-FAIL " + api_text + L" gle=" + std::to_wstring(gle);
        ReportText(L"mx.case[" + label + L"].stageT.result=" + std::wstring(ok ? L"ok" : L"failed") + L";gle=" + std::to_wstring(gle));
        if (!ok) {
            r.t_ok = false;
            return r;
        }
        ReportText(SnapshotToken(derived, label + L":derived-after", &derived_facts));
        if (!derived_facts.valid) {
            r.t_ok = false;
            r.t_text = L"T-INCOMPLETE derived-token snapshot after successful CreateRestrictedToken/DuplicateTokenEx";
            ReportText(L"mx.case[" + label + L"].stageT=" + r.t_text);
            return r;
        }
    }

    // Diagnostic-only comparison of the undocumented KernelBase helper used by
    // the authoritative LocalService probe. Run it against an unrestricted control,
    // the SCM-shaped simulated token, the actual SCM token/duplicate, and disposable
    // derivatives that disable S-1-5-33 only as an ordinary group. These derivatives
    // retain the source token's restricting-SID list; the source token is never changed.
    // This does not replace the CreateProcessW proof or alter production security.
    if (spec.id == L"S0-direct" || spec.id == L"M5-full" ||
        spec.id == L"R-direct" || spec.id == L"R-dup" ||
        spec.id == L"R-disable-writerestricted-group" ||
        spec.id == L"R-adjust-writerestricted-group" ||
        spec.id == L"R-adjust-control-group" ||
         spec.id == L"R-adjust-service-sid-group" ||
        spec.id == L"S0-adjust-control-group") {
        HANDLE test_token = spec.direct ? source : derived;
        if (spec.id == L"M5-full" || spec.id == L"R-direct") {
            ReportText(L"mx.case[" + label + L"].mapping-write-access-token={" +
                ProbeMappingWriteAccessForToken(test_token, ctx.package_sid_text) + L"}");
        }
        using CreateAppContainerTokenFunction = BOOL (WINAPI*)(
            HANDLE, PSECURITY_CAPABILITIES, PHANDLE);
        HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
        auto create_appcontainer_token = kernelbase
            ? reinterpret_cast<CreateAppContainerTokenFunction>(
                GetProcAddress(kernelbase, "CreateAppContainerToken"))
            : nullptr;
        if (!create_appcontainer_token) {
            ReportText(L"mx.case[" + label + L"].create-appcontainer-token=export-missing");
        } else {
            SECURITY_CAPABILITIES security{};
            security.AppContainerSid = ctx.package_sid;
            HANDLE appcontainer_token = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL created = create_appcontainer_token(
                test_token, &security, &appcontainer_token);
            const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
            DWORD is_appcontainer = 0;
            DWORD returned = 0;
            SetLastError(ERROR_SUCCESS);
            const BOOL query_ok = created && appcontainer_token &&
                GetTokenInformation(appcontainer_token, TokenIsAppContainer,
                    &is_appcontainer, sizeof(is_appcontainer), &returned);
            const DWORD query_error = query_ok ? ERROR_SUCCESS : GetLastError();
            ReportText(L"mx.case[" + label + L"].create-appcontainer-token=" +
                std::wstring(created ? L"success" : L"failed") +
                L";win32=" + std::to_wstring(create_error) +
                L";is-appcontainer=" +
                std::to_wstring(query_ok && is_appcontainer ? 1 : 0) +
                L";query-win32=" + std::to_wstring(query_error));
            if (appcontainer_token && !CloseHandle(appcontainer_token))
                throw std::runtime_error("CloseHandle(token-matrix CreateAppContainerToken result) failed with Win32 error " +
                    std::to_string(GetLastError()));

            // Handle-rights control: the authoritative SCM source handle may
            // have a narrower granted-access mask than a fresh duplicate. Compare
            // the API result using a disposable TOKEN_ALL_ACCESS primary duplicate.
            // This is diagnostic only; the SCM token itself is never modified.
            if (spec.id == L"R-direct") {
                HANDLE all_access_duplicate = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL duplicated = DuplicateTokenEx(
                    test_token, TOKEN_ALL_ACCESS, nullptr,
                    SecurityImpersonation, TokenPrimary, &all_access_duplicate);
                const DWORD duplicate_error = duplicated ? ERROR_SUCCESS : GetLastError();
                ReportText(L"mx.case[" + label + L"].all-access-duplicate=" +
                    std::wstring(duplicated ? L"success" : L"failed") +
                    L";win32=" + std::to_wstring(duplicate_error));
                if (duplicated && all_access_duplicate) {
                    HANDLE all_access_appcontainer = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL all_access_created = create_appcontainer_token(
                        all_access_duplicate, &security, &all_access_appcontainer);
                    const DWORD all_access_error = all_access_created
                        ? ERROR_SUCCESS : GetLastError();
                    DWORD all_access_is_appcontainer = 0;
                    DWORD all_access_returned = 0;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL all_access_query = all_access_created &&
                        all_access_appcontainer &&
                        GetTokenInformation(all_access_appcontainer, TokenIsAppContainer,
                            &all_access_is_appcontainer, sizeof(all_access_is_appcontainer),
                            &all_access_returned);
                    const DWORD all_access_query_error = all_access_query
                        ? ERROR_SUCCESS : GetLastError();
                    ReportText(L"mx.case[" + label + L"].create-appcontainer-token-all-access-duplicate=" +
                        std::wstring(all_access_created ? L"success" : L"failed") +
                        L";win32=" + std::to_wstring(all_access_error) +
                        L";is-appcontainer=" +
                        std::to_wstring(all_access_query && all_access_is_appcontainer ? 1 : 0) +
                        L";query-win32=" + std::to_wstring(all_access_query_error));
                    if (all_access_appcontainer && !CloseHandle(all_access_appcontainer))
                        throw std::runtime_error("CloseHandle(all-access duplicate AppContainer result) failed with Win32 error " +
                            std::to_string(GetLastError()));
                    if (!CloseHandle(all_access_duplicate))
                        throw std::runtime_error("CloseHandle(all-access token duplicate) failed with Win32 error " +
                            std::to_string(GetLastError()));
                }
            }
        }
    }

    // Behavioral self-test (files only) on the token that will be launched.
    {
        HANDLE test_token = spec.direct ? source : derived;
        const TokenFacts& facts = spec.direct ? source_facts : derived_facts;
        if (test_token && !files.empty()) {
            int mismatches = 0;
            bool ran = false;
            ReportText(RunSelfTest(test_token, facts, label, files, &mismatches, &ran));
            r.selftest_text = ran ? (mismatches == 0 ? L"semantics-verified" : L"semantics-MISMATCH(" + std::to_wstring(mismatches) + L")")
                                  : std::wstring(L"self-test-unavailable");
        }
    }

    HANDLE launch_token = spec.direct ? nullptr : derived;
    r.ac = LaunchFixture(launch_token, true, ctx, spec.id, label);
    ReportText(L"mx.case[" + label + L"].appcontainer-launch=" + r.ac.text + L";detail=" + LaunchDetail(r.ac));
    r.ord = LaunchFixture(launch_token, false, ctx, spec.id, label);
    ReportText(L"mx.case[" + label + L"].ordinary-twin=" + r.ord.text + L";detail=" + LaunchDetail(r.ord));
    r.launched = true;
    return r;
}

// ---------------------------------------------------------------- privileges (already held; enable only)
static void EnableSecurityPrivilegeForHarness() {
    ScopedTokenHandle token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_ADJUST_PRIVILEGES, &token.value),
        "OpenProcessToken(SeSecurityPrivilege for matrix root SACL)");
    LUID luid{};
    Check(LookupPrivilegeValueW(nullptr, SE_SECURITY_NAME, &luid),
        "LookupPrivilegeValueW(SeSecurityPrivilege for matrix root SACL)");
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Luid = luid;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    SetLastError(ERROR_SUCCESS);
    const BOOL adjusted = AdjustTokenPrivileges(token.value, FALSE, &privileges, 0, nullptr, nullptr);
    const DWORD error = GetLastError();
    token.CloseChecked("CloseHandle(SeSecurityPrivilege harness token)");
    if (!adjusted || error != ERROR_SUCCESS)
        throw std::runtime_error("enabling SeSecurityPrivilege for matrix root SACL failed with Win32 error " + std::to_string(error));
}


// ---------------------------------------------------------------- one phase (runs in the LocalService service)
static void RunPhase(wchar_t phase) {
    if (g_fixture_path.empty()) throw std::runtime_error("token matrix fixture path is missing");
    if (g_token_matrix_profile_name.empty()) throw std::runtime_error("token matrix profile name is missing");
    PhaseContext ctx;
    ctx.phase = phase;
    ctx.fixture = g_fixture_path;
    ctx.cwd = g_staging_path;

    PSID package_raw = nullptr;
    const HRESULT derive = DeriveAppContainerSidFromAppContainerName(g_token_matrix_profile_name.c_str(), &package_raw);
    if (FAILED(derive))
        throw std::runtime_error("matrix AppContainer package SID resolution failed with HRESULT " +
            std::to_string(static_cast<unsigned long>(derive)));
    ScopedSidAllocation package;
    package.value = package_raw;
    if (!package.value || !IsValidSid(package.value)) throw std::runtime_error("matrix AppContainer package SID is invalid");
    ctx.package_sid = package.value;
    ctx.package_sid_text = SidTextSafe(package.value);
    ctx.service_sid = LookupServiceSid(g_service_name);

    ReportText(L"mx.phase=" + std::wstring(1, phase) + L";expected-service-sid-type=" +
        std::wstring(phase == L'A' ? L"UNRESTRICTED" : L"RESTRICTED"));
    ReportText(L"mx.service-identity=service-name:" + g_service_name +
        L";process-id:" + std::to_wstring(GetCurrentProcessId()) +
        L";service-sid:" + ctx.service_sid);
    ReportText(L"mx.service-sid=" + ctx.service_sid);
    ReportText(L"mx.package-sid=" + ctx.package_sid_text);

    ScopedTokenHandle source;
    SetLastError(ERROR_SUCCESS);
    const BOOL opened = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY, &source.value);
    const DWORD source_gle = opened ? ERROR_SUCCESS : GetLastError();
    ReportText(L"mx.source-token-open=" + std::wstring(opened ? L"ok" : L"failed") + L";gle=" + std::to_wstring(source_gle));

    // Phase validation: reject an invalid comparison before any case runs.
    TokenFacts process_facts;
    {
        ScopedTokenHandle query;
        Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &query.value), "OpenProcessToken(token matrix phase validation)");
        ReportText(SnapshotToken(query.value, std::wstring(1, phase) + L":process-token", &process_facts));
    }
    // AccessCheck requires an impersonation token. Duplicate the exact service
    // process token without changing its groups, privileges, or restrictions.
    ScopedTokenHandle access_check_token;
    Check(DuplicateTokenEx(source.value, TOKEN_QUERY, nullptr, SecurityImpersonation,
        TokenImpersonation, &access_check_token.value),
        "DuplicateTokenEx(read-only registry AccessCheck token)");

    // Compare the caller process's own LocalService profile/registry access in
    // unrestricted and SCM-restricted service phases. CreateAppContainerToken
    // performs namespace/profile setup in the caller context, so source-token
    // composition alone cannot explain its result. These are read/open probes
    // only: no registry values, ACLs, profiles, or token state are modified.
    {
        const std::wstring mapping_path =
            L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppContainer\\Mappings";
        HKEY current_user = nullptr;
        SetLastError(ERROR_SUCCESS);
        const LSTATUS current_user_status = RegOpenCurrentUser(KEY_READ, &current_user);
        LSTATUS mapping_read_status = ERROR_INVALID_HANDLE;
        LSTATUS mapping_write_open_status = ERROR_INVALID_HANDLE;
        LSTATUS mapping_set_value_open_status = ERROR_INVALID_HANDLE;
        LSTATUS mapping_create_subkey_open_status = ERROR_INVALID_HANDLE;
        std::wstring mapping_security_sddl = L"<unavailable>";
        if (current_user_status == ERROR_SUCCESS) {
            HKEY mapping_read = nullptr;
            mapping_read_status = RegOpenKeyExW(current_user, mapping_path.c_str(), 0,
                KEY_READ, &mapping_read);
            if (mapping_read) {
                DWORD security_bytes = 0;
                const SECURITY_INFORMATION security_info =
                    OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
                const LSTATUS size_status = RegGetKeySecurity(mapping_read, security_info, nullptr, &security_bytes);
                if (size_status == ERROR_INSUFFICIENT_BUFFER && security_bytes != 0) {
                    std::vector<BYTE> security_buffer(security_bytes);
                    const LSTATUS security_status = RegGetKeySecurity(mapping_read, security_info,
                        reinterpret_cast<PSECURITY_DESCRIPTOR>(security_buffer.data()), &security_bytes);
                    if (security_status == ERROR_SUCCESS) {
                        LPWSTR security_text = nullptr;
                        if (ConvertSecurityDescriptorToStringSecurityDescriptorW(
                            reinterpret_cast<PSECURITY_DESCRIPTOR>(security_buffer.data()),
                            SDDL_REVISION_1, security_info, &security_text, nullptr)) {
                            mapping_security_sddl = security_text;
                            LocalFree(security_text);
                        } else {
                            mapping_security_sddl = L"<sddl-conversion-failed:" + std::to_wstring(GetLastError()) + L">";
                        }
                    } else {
                        mapping_security_sddl = L"<security-query-failed:" + std::to_wstring(security_status) + L">";
                    }
                } else {
                    mapping_security_sddl = L"<security-size-query-failed:" + std::to_wstring(size_status) + L">";
                }
                RegCloseKey(mapping_read);
            }
            HKEY mapping_write = nullptr;
            mapping_write_open_status = RegOpenKeyExW(current_user, mapping_path.c_str(), 0,
                KEY_SET_VALUE | KEY_CREATE_SUB_KEY, &mapping_write);
            if (mapping_write) RegCloseKey(mapping_write);
            HKEY mapping_set_value = nullptr;
            mapping_set_value_open_status = RegOpenKeyExW(current_user, mapping_path.c_str(), 0,
                KEY_SET_VALUE, &mapping_set_value);
            if (mapping_set_value) RegCloseKey(mapping_set_value);
            HKEY mapping_create_subkey = nullptr;
            mapping_create_subkey_open_status = RegOpenKeyExW(current_user, mapping_path.c_str(), 0,
                KEY_CREATE_SUB_KEY, &mapping_create_subkey);
            if (mapping_create_subkey) RegCloseKey(mapping_create_subkey);
            // Identify which individual key in the AppContainer mapping
            // path grants or denies write-open rights. The full-path probe above
            // can report only the final result; this read/open-only walk checks
            // each component independently and never changes registry data or ACLs.
            const std::vector<std::wstring> mapping_components = {
                L"Software", L"Classes", L"Local Settings", L"Software",
                L"Microsoft", L"Windows", L"CurrentVersion", L"AppContainer",
                L"Mappings"
            };
            HKEY traversal_parent = current_user;
            std::vector<HKEY> traversal_handles;
            std::wstring traversed_path;
            for (const auto& component : mapping_components) {
                traversed_path += (traversed_path.empty() ? L"" : L"\\") + component;
                HKEY component_read = nullptr;
                const LSTATUS component_read_status = RegOpenKeyExW(
                    traversal_parent, component.c_str(), 0, KEY_READ, &component_read);
                LSTATUS component_set_value_status = ERROR_INVALID_HANDLE;
                LSTATUS component_create_subkey_status = ERROR_INVALID_HANDLE;
                if (component_read_status == ERROR_SUCCESS) {
                    HKEY component_set_value = nullptr;
                    component_set_value_status = RegOpenKeyExW(
                        traversal_parent, component.c_str(), 0,
                        KEY_SET_VALUE, &component_set_value);
                    if (component_set_value) RegCloseKey(component_set_value);
                    HKEY component_create_subkey = nullptr;
                    component_create_subkey_status = RegOpenKeyExW(
                        traversal_parent, component.c_str(), 0,
                        KEY_CREATE_SUB_KEY, &component_create_subkey);
                    if (component_create_subkey) RegCloseKey(component_create_subkey);
                    traversal_handles.push_back(component_read);
                    traversal_parent = component_read;
                }
                const std::wstring set_value_access_check = component_read_status == ERROR_SUCCESS
                    ? RegistryAccessCheckText(component_read, access_check_token.value, KEY_SET_VALUE)
                    : L"not-run";
                const std::wstring create_subkey_access_check = component_read_status == ERROR_SUCCESS
                    ? RegistryAccessCheckText(component_read, access_check_token.value, KEY_CREATE_SUB_KEY)
                    : L"not-run";
                ReportText(L"mx.mapping-component-access[" + std::wstring(1, phase) + L"]=" +
                    L"path=" + traversed_path +
                    L";read-open=" + std::to_wstring(component_read_status) +
                    L";set-value-open=" + std::to_wstring(component_set_value_status) +
                    L";create-subkey-open=" + std::to_wstring(component_create_subkey_status) +
                    L";set-value-AccessCheck={" + set_value_access_check + L"}" +
                    L";create-subkey-AccessCheck={" + create_subkey_access_check + L"}");
                if (component_read_status != ERROR_SUCCESS) break;
            }
            for (auto it = traversal_handles.rbegin(); it != traversal_handles.rend(); ++it)
                RegCloseKey(*it);
            RegCloseKey(current_user);
        }
        PWSTR profile_path = nullptr;
        const HRESULT profile_path_status =
            GetAppContainerFolderPath(ctx.package_sid_text.c_str(), &profile_path);
        if (profile_path) CoTaskMemFree(profile_path);
        std::wstringstream profile_status;
        profile_status << L"0x" << std::hex << std::uppercase
            << static_cast<unsigned long>(profile_path_status);
        ReportText(L"mx.caller-profile-access[" + std::wstring(1, phase) + L"]=" +
            L"reg-open-current-user=" + std::to_wstring(current_user_status) +
            L";mapping-read-open=" + std::to_wstring(mapping_read_status) +
            L";mapping-write-open=" + std::to_wstring(mapping_write_open_status) +
            L";mapping-set-value-open=" + std::to_wstring(mapping_set_value_open_status) +
            L";mapping-create-subkey-open=" + std::to_wstring(mapping_create_subkey_open_status) +
            L";mapping-security-sddl=" + mapping_security_sddl +
            L";appcontainer-folder-hr=" + profile_status.str());
    }

    std::wstring reason;
    bool service_group = false;
    for (const auto& g : process_facts.groups) {
        if (SameSid(g.sid, ctx.service_sid) && (g.attrs & SE_GROUP_ENABLED) != 0 &&
            (g.attrs & SE_GROUP_USE_FOR_DENY_ONLY) == 0) service_group = true;
        if ((g.attrs & SE_GROUP_LOGON_ID) == SE_GROUP_LOGON_ID && ctx.logon_sid.empty()) ctx.logon_sid = g.sid;
    }
    std::vector<std::wstring> restricted_sids;
    for (const auto& r : process_facts.restricted) restricted_sids.push_back(r.sid);
    if (!process_facts.valid) reason = L"process token snapshot incomplete";
    else if (!SameSid(process_facts.user_sid, L"S-1-5-19")) reason = L"token user is not LocalService (S-1-5-19)";
    else if (!service_group) reason = L"token is missing the per-service SID group";
    else if (ctx.logon_sid.empty()) reason = L"token has no logon SID group";
    else if (phase == L'A' && !restricted_sids.empty()) reason = L"phase A token unexpectedly has restricting SIDs";
    else if (phase == L'B' && (!ListHas(restricted_sids, ctx.service_sid) || !ListHas(restricted_sids, L"S-1-1-0") ||
        !ListHas(restricted_sids, L"S-1-5-33"))) reason = L"phase B token lacks the service SID, Everyone or S-1-5-33 restricting SIDs";
    ReportText(L"mx.phase-valid=" + std::wstring(reason.empty() ? L"1" : L"0") + (reason.empty() ? L"" : L";reason=" + reason));
    if (!reason.empty()) throw std::runtime_error("invalid phase configuration: " + ToNarrow(reason));

    HWINSTA station = GetProcessWindowStation();
    Check(station != nullptr, "GetProcessWindowStation(token matrix)");
    ReportText(L"mx.acl.station=" + UserObjectDaclText(station));

    // The elevated harness creates one fresh root per phase with the required low-integrity
    // label. LocalService must not need SeSecurityPrivilege merely to set up diagnostic files.
    ctx.root = g_staging_path + L"\\matrix-private-" + std::wstring(1, phase);
    const DWORD root_attributes = GetFileAttributesW(ctx.root.c_str());
    if (root_attributes == INVALID_FILE_ATTRIBUTES || (root_attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        throw std::runtime_error("pre-created phase root is missing or is not a directory");
    ReportText(L"mx.acl.staging=" + FileDaclText(ctx.root));

    ctx.desktop_name = L"midSundayMatrix-" + std::to_wstring(GetCurrentProcessId());
    const std::wstring desktop_sddl = L"O:LSG:LSD:P(A;;0xF01FF;;;LS)(A;;0xF01FF;;;" + ctx.package_sid_text +
        L")(A;;0xF01FF;;;" + ctx.service_sid + L")(A;;0xF01FF;;;RC)(A;;0x00000081;;;SY)S:(ML;;NW;;;LW)";
    ScopedDesktopHandle desktop;
    {
        ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
        Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(desktop_sddl.c_str(), SDDL_REVISION_1, &descriptor.value, nullptr),
            "ConvertStringSecurityDescriptorToSecurityDescriptorW(token matrix desktop)");
        SECURITY_ATTRIBUTES attributes{};
        attributes.nLength = sizeof(attributes);
        attributes.lpSecurityDescriptor = descriptor.value;
        desktop.value = CreateDesktopW(ctx.desktop_name.c_str(), nullptr, nullptr, 0, 0x000F01FF, &attributes);
        Check(desktop.value != nullptr, "CreateDesktopW(token matrix private desktop)");
    }
    ReportText(L"mx.acl.desktop=" + UserObjectDaclText(desktop.value));

    const std::vector<std::wstring> principals = {L"S-1-1-0", ctx.service_sid, ctx.logon_sid, L"S-1-5-33",
        L"S-1-5-19", L"S-1-5-32-545", ctx.package_sid_text, L"S-1-15-2-1"};
    const std::vector<SelfTestFile> files = CreateSelfTestFiles(ctx.root + L"\\selftest", principals, L"S-1-5-19");

    std::vector<CaseSpec> specs;
    auto add = [&](const std::wstring& id, const std::wstring& kind, const std::wstring& recipe) -> CaseSpec& {
        specs.push_back(CaseSpec());
        specs.back().id = id;
        specs.back().kind = kind;
        specs.back().recipe = recipe;
        return specs.back();
    };
    const std::wstring sim = L"SIMULATED-DIAGNOSTIC";
    if (phase == L'A') {
        add(L"S0-direct", L"CONTROL", L"service's own UNRESTRICTED token, CreateProcessW (authoritative call shape)").direct = true;
        add(L"S1-dup", L"CONTROL", L"DuplicateTokenEx primary copy, CreateProcessAsUserW").duplicate_only = true;
        // Positive control for the restricted-SCM AdjustTokenGroups failures:
        // run the same disposable impersonation-token adjustment on the ordinary
        // LocalService bootstrap token. The source token is never modified.
        CaseSpec& bootstrap_adjust_control = add(
            L"S0-adjust-control-group", L"CONTROL",
            L"Disposable bootstrap-token impersonation duplicate; disable ordinary S-1-5-11 only as an AdjustTokenGroups positive control");
        bootstrap_adjust_control.disable_group_after_duplicate = true;
        bootstrap_adjust_control.disable_sids = {L"S-1-5-11"};
        // S-1-5-11 is marked SE_GROUP_MANDATORY in the bootstrap token.
        // Add a separate control using its enabled service SID group, whose
        // observed attributes are non-mandatory, to distinguish a mandatory-
        // group restriction from a broader AdjustTokenGroups problem.
        CaseSpec& bootstrap_nonmandatory_adjust_control = add(
            L"S0-adjust-nonmandatory-control", L"CONTROL",
            L"Disposable bootstrap-token impersonation duplicate; disable its enabled non-mandatory service SID group");
        bootstrap_nonmandatory_adjust_control.disable_group_after_duplicate = true;
        bootstrap_nonmandatory_adjust_control.disable_sids = {ctx.service_sid};
        const std::vector<std::wstring> m5 = {ctx.service_sid, L"S-1-1-0", ctx.logon_sid, L"S-1-5-33"};
        auto one = [&](const std::wstring& id, const std::wstring& sid, const std::wstring& what) {
            CaseSpec& c = add(id, sim, L"write-restricted; restricting list = " + what);
            c.restricted_api = true; c.write_restricted = true; c.restrict_sids = {sid};
        };
        one(L"M1-service", ctx.service_sid, L"service SID only");
        one(L"M2-everyone", L"S-1-1-0", L"Everyone only");
        one(L"M3-logon", ctx.logon_sid, L"logon SID only");
        one(L"M4-writerestricted", L"S-1-5-33", L"S-1-5-33 only");
        {
            CaseSpec& c = add(L"M5-full", sim, L"write-restricted; restricting list = service SID, Everyone, logon SID, S-1-5-33 (mimics the SCM list)");
            c.restricted_api = true; c.write_restricted = true; c.restrict_sids = m5;
        }
        {
            CaseSpec& c = add(L"Cmax", sim, L"write-restricted; restricting list = user SID + every ENABLED, non-deny-only, non-integrity group of the unrestricted token (ceiling)");
            c.restricted_api = true; c.write_restricted = true;
            if (!process_facts.user_sid.empty()) c.restrict_sids.push_back(process_facts.user_sid);
            for (const auto& g : process_facts.groups)
                if ((g.attrs & SE_GROUP_ENABLED) != 0 && (g.attrs & SE_GROUP_USE_FOR_DENY_ONLY) == 0 &&
                    (g.attrs & SE_GROUP_INTEGRITY) == 0 && !ListHas(c.restrict_sids, g.sid))
                    c.restrict_sids.push_back(g.sid);
        }
        const wchar_t* leave_names[4] = {L"L1-no-service", L"L2-no-everyone", L"L3-no-logon", L"L4-no-writerestricted"};
        const wchar_t* leave_what[4] = {L"service SID", L"Everyone", L"logon SID", L"S-1-5-33"};
        for (size_t omit = 0; omit < 4; ++omit) {
            CaseSpec& c = add(leave_names[omit], sim, std::wstring(L"write-restricted; M5 list without ") + leave_what[omit]);
            c.restricted_api = true; c.write_restricted = true;
            for (size_t i = 0; i < m5.size(); ++i) if (i != omit) c.restrict_sids.push_back(m5[i]);
        }
        {
            CaseSpec& c = add(L"P1-M5-plus-package", sim, L"write-restricted; M5 list plus the AppContainer package SID (ACL hypothesis, diagnostic only)");
            c.restricted_api = true; c.write_restricted = true; c.restrict_sids = m5; c.restrict_sids.push_back(ctx.package_sid_text);
        }
        {
            CaseSpec& c = add(L"P2-M5-plus-allapps", sim, L"write-restricted; M5 list plus S-1-15-2-1 ALL APPLICATION PACKAGES (ACL hypothesis, diagnostic only)");
            c.restricted_api = true; c.write_restricted = true; c.restrict_sids = m5; c.restrict_sids.push_back(L"S-1-15-2-1");
        }
    } else {
        add(L"R-direct", L"AUTHORITATIVE-SCM-TOKEN", L"service's own SCM-created RESTRICTED token, CreateProcessW (authoritative call shape)").direct = true;
        add(L"R-dup", L"AUTHORITATIVE-SCM-TOKEN", L"DuplicateTokenEx primary copy of the SCM-created RESTRICTED token, CreateProcessAsUserW").duplicate_only = true;
        // The SCM token contains S-1-5-33 (Write Restricted) both as an enabled
        // ordinary group and in its restricting-SID list. The simulated M5 token
        // has the same four restricting SIDs but omits S-1-5-33 from ordinary
        // groups. On a disposable SCM-token derivative, disable only the ordinary
        // group entry while explicitly passing the exact existing restricting-SID
        // list. CreateRestrictedToken intersects this list with the source token's
        // existing restrictions, so this preserves the four-SID restriction set.
        // The source SCM token itself is never changed.
        const std::vector<std::wstring> scm_restricting_sids = {
            ctx.service_sid, L"S-1-1-0", ctx.logon_sid, L"S-1-5-33"};
        CaseSpec& write_restricted_group = add(
            L"R-disable-writerestricted-group", sim,
            L"CreateRestrictedToken disables S-1-5-33 as an ordinary group while retaining the exact four restricting SIDs");
        write_restricted_group.restricted_api = true;
        write_restricted_group.write_restricted = true;
        write_restricted_group.disable_sids = {L"S-1-5-33"};
        write_restricted_group.restrict_sids = scm_restricting_sids;
        CaseSpec& adjusted_write_restricted_group = add(
            L"R-adjust-writerestricted-group", sim,
            L"Duplicate the exact SCM token, disable S-1-5-33 only as a normal group with AdjustTokenGroups, retain all restricting SIDs, then CreateProcessAsUserW");
        adjusted_write_restricted_group.disable_group_after_duplicate = true;
        adjusted_write_restricted_group.disable_sids = {L"S-1-5-33"};
        CaseSpec& adjusted_control_group = add(
            L"R-adjust-control-group", sim,
            L"Disposable duplicate of the exact SCM token; disable ordinary S-1-5-11 only as a control, retain all restricting SIDs");
        adjusted_control_group.disable_group_after_duplicate = true;
        adjusted_control_group.disable_sids = {L"S-1-5-11"};
        // The SCM token's service SID group is enabled but non-mandatory
        // (attrs 0xE), unlike S-1-5-11 and S-1-5-33 (attrs 0x7).
        // Compare the successful bootstrap non-mandatory control against
        // the same adjustment on a disposable SCM-token duplicate. The
        // service SID remains in the restricting-SID list; only its ordinary
        // group entry is disabled on the duplicate.
        CaseSpec& adjusted_service_sid_group = add(
            L"R-adjust-service-sid-group", sim,
            L"Disposable SCM-token duplicate; disable its enabled non-mandatory service SID only as an ordinary group; retain restricting SIDs");
        adjusted_service_sid_group.disable_group_after_duplicate = true;
        adjusted_service_sid_group.disable_sids = {ctx.service_sid};
    }

    for (const auto& spec : specs) {
        CaseResult result;
        try {
            result = RunCase(source.value, source_gle, spec, ctx, files);
        } catch (const std::exception& error) {
            result.phase = phase;
            result.id = spec.id;
            result.kind = spec.kind;
            result.recipe = spec.recipe;
            result.t_text = L"HARNESS-ERROR " + FromUtf8Ascii(error.what());
            ReportText(L"mx.case[" + std::wstring(1, phase) + L":" + spec.id + L"].harness-error=" + FromUtf8Ascii(error.what()));
        }
        ReportText(SummaryLine(result));
    }
    ReportText(L"mx.phase-complete=" + std::wstring(1, phase));
    desktop.CloseChecked("CloseDesktop(token matrix private desktop)");
}

// ---------------------------------------------------------------- service modes (LocalService context)
enum Mode { kNone = 0, kProvision, kPrepareStation, kPhaseA, kPhaseB, kRestoreStation, kDeleteProfile };
static const wchar_t* ModeName(int mode) {
    switch (mode) {
    case kProvision: return L"provision";
    case kPrepareStation: return L"prepare-station";
    case kPhaseA: return L"phase-A";
    case kPhaseB: return L"phase-B";
    case kRestoreStation: return L"restore-station";
    case kDeleteProfile: return L"delete-profile";
    default: return L"none";
    }
}
static int ParseMode(const std::wstring& argument) {
    const std::wstring prefix = L"--token-matrix-";
    if (argument.size() <= prefix.size() || argument.compare(0, prefix.size(), prefix) != 0) return kNone;
    const std::wstring name = argument.substr(prefix.size());
    for (int mode = kProvision; mode <= kDeleteProfile; ++mode)
        if (name == ModeName(mode)) return mode;
    return kNone;
}
static std::wstring HresultText(HRESULT hr) { return L"0x" + Hex(static_cast<unsigned long>(hr), 8); }

static void ModeProvision() {
    PSID raw = nullptr;
    HRESULT hr = CreateAppContainerProfile(g_token_matrix_profile_name.c_str(), L"midSunday token matrix probe",
        L"Disposable AppContainer profile for the token-composition matrix", nullptr, 0, &raw);
    if (hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)) {
        ReportText(L"mx.profile-created=0");
        ReportText(L"mx.profile-preexisting=1");
        throw std::runtime_error("matrix AppContainer profile name already exists; refusing to reuse or delete a profile not created by this run");
    }
    if (FAILED(hr))
        throw std::runtime_error("matrix AppContainer profile provisioning failed with HRESULT " +
            std::to_string(static_cast<unsigned long>(hr)));
    // Record ownership immediately after successful creation so later provisioning failures
    // can still trigger cleanup, while a name collision can never authorize deletion.
    ReportText(L"mx.profile-created=1");
    ReportText(L"mx.profile-preexisting=0");
    ScopedSidAllocation sid;
    sid.value = raw;
    if (!sid.value || !IsValidSid(sid.value)) throw std::runtime_error("matrix AppContainer profile returned an invalid SID");
    const std::wstring sid_text = SidTextSafe(sid.value);
    PWSTR folder = nullptr;
    const HRESULT folder_hr = GetAppContainerFolderPath(sid_text.c_str(), &folder);
    if (folder) CoTaskMemFree(folder);
    ReportText(L"mx.profile=ready;preexisting=0");
    ReportText(L"mx.package-sid=" + sid_text);
    ReportText(L"mx.profile-folder-hr=" + HresultText(folder_hr));
}
static void ModePrepareStation() {
    HWINSTA process_station = GetProcessWindowStation();
    Check(process_station != nullptr, "GetProcessWindowStation(token matrix station preparation)");
    const std::wstring station_name = UserObjectName(process_station, "GetUserObjectInformationW(token matrix station name)");
    ScopedWindowStationHandle station_handle;
    station_handle.value = OpenWindowStationW(station_name.c_str(), FALSE, READ_CONTROL | WRITE_DAC | WINSTA_READATTRIBUTES);
    Check(station_handle.value != nullptr, "OpenWindowStationW(token matrix owned LocalService station)");
    HWINSTA station = station_handle.value;
    ScopedUserObjectDaclRestore original(station);
    PSID package_raw = nullptr;
    const HRESULT hr = DeriveAppContainerSidFromAppContainerName(g_token_matrix_profile_name.c_str(), &package_raw);
    if (FAILED(hr))
        throw std::runtime_error("matrix station preparation could not resolve the AppContainer SID; HRESULT " +
            std::to_string(static_cast<unsigned long>(hr)));
    ScopedSidAllocation package;
    package.value = package_raw;
    if (!package.value || !IsValidSid(package.value)) throw std::runtime_error("matrix station preparation received an invalid package SID");
    const std::wstring service_sid = LookupServiceSid(g_service_name);
    original.PersistOriginalDescriptor(g_report_path + L".station-dacl.bin");
    // Same six-ACE allow-list shape as the authoritative probe, using the matrix package SID.
    const std::wstring sddl = L"O:LSG:LSD:(A;;0xF037F;;;LS)(A;;0x20327;;;" + SidTextSafe(package.value) +
        L")(A;;0x0006032F;;;" + service_sid + L")(A;;0xF037F;;;RC)(A;;CR;;;BA)(A;;0x00000023;;;SY)";
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor.value, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(token matrix station DACL)");
    SECURITY_INFORMATION information = DACL_SECURITY_INFORMATION;
    Check(SetUserObjectSecurity(station, &information, descriptor.value), "SetUserObjectSecurity(token matrix station DACL)");
    descriptor.CloseChecked("LocalFree(token matrix station descriptor)");
    const std::wstring text = UserObjectDaclText(station);
    ReportText(L"mx.acl.station-prepared=" + text);
    if (text.compare(0, 6, L"aces=6") != 0) throw std::runtime_error("matrix prepared station DACL is not the expected six-ACE allow-list");
    ReportText(L"mx.station-prepared=1");
    original.DisarmAfterHandoff();
}
static void ModeRestoreStation() {
    HWINSTA process_station = GetProcessWindowStation();
    Check(process_station != nullptr, "GetProcessWindowStation(token matrix station restore)");
    const std::wstring station_name = UserObjectName(process_station, "GetUserObjectInformationW(token matrix restore station name)");
    ScopedWindowStationHandle station_handle;
    station_handle.value = OpenWindowStationW(station_name.c_str(), FALSE, READ_CONTROL | WRITE_DAC | WINSTA_READATTRIBUTES);
    Check(station_handle.value != nullptr, "OpenWindowStationW(token matrix owned station restore)");
    HWINSTA station = station_handle.value;
    ScopedUserObjectDaclRestore restore(station, g_report_path + L".station-dacl.bin");
    BOOL present = FALSE, defaulted = FALSE;
    PACL original_dacl = nullptr;
    Check(GetSecurityDescriptorDacl(reinterpret_cast<PSECURITY_DESCRIPTOR>(restore.original_descriptor.data()),
        &present, &original_dacl, &defaulted), "GetSecurityDescriptorDacl(token matrix saved original station DACL)");
    const std::wstring original_text = present ? DaclText(original_dacl) : std::wstring(L"NO-DACL");
    restore.RestoreChecked();
    const std::wstring now_text = UserObjectDaclText(station);
    ReportText(L"mx.station-restored=1");
    const bool same = (now_text == original_text);
    ReportText(L"mx.station-restored-matches-original=" + std::wstring(same ? L"1" : L"0"));
    if (!same) {
        ReportText(L"mx.station-original=" + original_text);
        ReportText(L"mx.station-now=" + now_text);
        throw std::runtime_error("restored station DACL does not match the saved original");
    }
}
static void ModeDeleteProfile() {
    PSID raw = nullptr;
    const HRESULT derive = DeriveAppContainerSidFromAppContainerName(g_token_matrix_profile_name.c_str(), &raw);
    if (FAILED(derive))
        throw std::runtime_error("matrix profile deletion could not resolve the SID; HRESULT " +
            std::to_string(static_cast<unsigned long>(derive)));
    ScopedSidAllocation sid;
    sid.value = raw;
    const std::wstring sid_text = SidTextSafe(sid.value);
    PWSTR before = nullptr;
    const HRESULT before_hr = GetAppContainerFolderPath(sid_text.c_str(), &before);
    if (before) CoTaskMemFree(before);
    const HRESULT delete_hr = DeleteAppContainerProfile(g_token_matrix_profile_name.c_str());
    PWSTR after = nullptr;
    const HRESULT after_hr = GetAppContainerFolderPath(sid_text.c_str(), &after);
    if (after) CoTaskMemFree(after);
    ReportText(L"mx.profile-folder-before=" + HresultText(before_hr) + L";delete=" + HresultText(delete_hr) +
        L";folder-after=" + HresultText(after_hr));
    if (FAILED(delete_hr)) throw std::runtime_error("DeleteAppContainerProfile failed");
    if (SUCCEEDED(after_hr)) throw std::runtime_error("matrix AppContainer profile folder still resolves after deletion");
    ReportText(L"mx.profile-deleted=1");
}
static void RunServiceMode() {
    const int mode = g_token_matrix_mode;
    const std::wstring name = ModeName(mode);
    try {
        ReportText(L"mx.mode-start=" + name);
        if (mode == kPhaseA || mode == kPhaseB) ReportStatus(SERVICE_RUNNING);
        switch (mode) {
        case kProvision: ModeProvision(); break;
        case kPrepareStation: ModePrepareStation(); break;
        case kPhaseA: RunPhase(L'A'); break;
        case kPhaseB: RunPhase(L'B'); break;
        case kRestoreStation: ModeRestoreStation(); break;
        case kDeleteProfile: ModeDeleteProfile(); break;
        default: throw std::runtime_error("unknown token matrix service mode");
        }
        ReportText(L"mx.mode-done=" + name);
        ReportStatus(SERVICE_STOPPED);
    } catch (const std::exception& error) {
        try { ReportText(L"mx.mode-error[" + name + L"]=" + FromUtf8Ascii(error.what())); } catch (...) {}
        ReportStatus(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR);
    }
}

// ---------------------------------------------------------------- orchestrator (administrator harness)
static void Out(const std::wstring& s) {
    std::cout << ToNarrow(s) << "\n";
    std::cout.flush();
}
static std::wstring ReadValue(const std::wstring& text, const std::wstring& key) {
    const std::wstring needle = key + L"=";
    size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::wstring::npos) {
        if (pos == 0 || text[pos - 1] == L'\n') {
            const size_t start = pos + needle.size();
            const size_t end = text.find_first_of(L"\r\n", start);
            return text.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
        }
        pos += needle.size();
    }
    return L"";
}
static std::vector<std::wstring> SplitLines(const std::wstring& text) {
    std::vector<std::wstring> lines;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(start, end - start);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (!line.empty()) lines.push_back(line);
        start = end + 1;
    }
    return lines;
}
static std::vector<std::wstring> SplitFields(const std::wstring& line) {
    std::vector<std::wstring> fields;
    size_t start = 0;
    for (;;) {
        const size_t bar = line.find(L'|', start);
        if (bar == std::wstring::npos) { fields.push_back(line.substr(start)); break; }
        fields.push_back(line.substr(start, bar - start));
        start = bar + 1;
    }
    return fields;
}

struct MatrixRun {
    std::wstring executable, fixture, name, profile_name, report_dir, staging_parent;
    std::wstring service_sid, package_sid;
    ScopedServiceHandle manager;
    ScopedServiceHandle service;
    bool profile_created_by_run = false;
    bool profile_deleted = false;
    bool report_dir_created = false;
    bool staging_parent_created = false;
    bool preserve_report_dir = false;
    bool service_deleted = false;
    MatrixRun() = default;
    MatrixRun(const MatrixRun&) = delete;
    MatrixRun& operator=(const MatrixRun&) = delete;
};
static std::wstring BinaryPath(const MatrixRun& r, const std::wstring& mode, const std::wstring& report) {
    return Quote(r.executable) + L" --service " + Quote(r.name) + L" " + Quote(report) + L" " + Quote(r.staging_parent) +
        L" " + Quote(r.profile_name) + L" " + Quote(r.fixture) + L" --token-matrix-" + mode;
}
static void SetSidType(MatrixRun& r, DWORD type) {
    SERVICE_SID_INFO info{};
    info.dwServiceSidType = type;
    Check(ChangeServiceConfig2W(r.service.value, SERVICE_CONFIG_SERVICE_SID_INFO, &info),
        "ChangeServiceConfig2W(token matrix service SID type)");
}
static DWORD ReadSidType(MatrixRun& r) {
    DWORD needed = 0;
    SetLastError(ERROR_SUCCESS);
    const BOOL sized = QueryServiceConfig2W(r.service.value, SERVICE_CONFIG_SERVICE_SID_INFO, nullptr, 0, &needed);
    if (sized || GetLastError() != ERROR_INSUFFICIENT_BUFFER || needed < sizeof(SERVICE_SID_INFO))
        throw std::runtime_error("QueryServiceConfig2W(service SID type) sizing failed");
    std::vector<BYTE> storage(needed);
    Check(QueryServiceConfig2W(r.service.value, SERVICE_CONFIG_SERVICE_SID_INFO, storage.data(), needed, &needed),
        "QueryServiceConfig2W(token matrix service SID type)");
    return reinterpret_cast<SERVICE_SID_INFO*>(storage.data())->dwServiceSidType;
}
static void SetAndVerifySidType(MatrixRun& r, DWORD type, const wchar_t* label) {
    SetSidType(r, type);
    const DWORD read_back = ReadSidType(r);
    Out(std::wstring(L"service-sid-type[") + label + L"]=set:" + std::to_wstring(type) + L",read-back:" + std::to_wstring(read_back));
    if (read_back != type) throw std::runtime_error("service SID type read-back does not match the requested type");
}
static bool WaitServiceStopped(MatrixRun& r, DWORD timeout_ms) {
    const DWORD begin = GetTickCount();
    while (GetTickCount() - begin < timeout_ms) {
        SERVICE_STATUS status{};
        if (!QueryServiceStatus(r.service.value, &status)) return false;
        if (status.dwCurrentState == SERVICE_STOPPED) return true;
        Sleep(100);
    }
    return false;
}
// Runs one service mode and waits for its completion marker. Returns true only on a clean finish.
static bool RunMode(MatrixRun& r, const std::wstring& mode, const std::wstring& report, DWORD timeout_ms, std::wstring* failure) {
    const std::wstring binary = BinaryPath(r, mode, report);
    SetLastError(ERROR_SUCCESS);
    if (!ChangeServiceConfigW(r.service.value, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE, binary.c_str(),
            nullptr, nullptr, nullptr, nullptr, nullptr, nullptr)) {
        *failure = L"ChangeServiceConfigW failed gle=" + std::to_wstring(GetLastError());
        return false;
    }
    SetLastError(ERROR_SUCCESS);
    if (!StartServiceW(r.service.value, 0, nullptr)) {
        *failure = L"StartServiceW failed gle=" + std::to_wstring(GetLastError());
        return false;
    }
    const std::wstring done_marker = L"mx.mode-done=" + mode;
    const std::wstring error_marker = L"mx.mode-error[" + mode + L"]=";
    const DWORD begin = GetTickCount();
    bool done = false, errored = false;
    while (GetTickCount() - begin < timeout_ms) {
        const std::wstring text = ReadFile(report);
        if (text.find(done_marker) != std::wstring::npos) { done = true; break; }
        if (text.find(error_marker) != std::wstring::npos) { errored = true; break; }
        SERVICE_STATUS status{};
        if (!QueryServiceStatus(r.service.value, &status)) break;
        if (status.dwCurrentState == SERVICE_STOPPED) {
            const std::wstring last = ReadFile(report);
            done = last.find(done_marker) != std::wstring::npos;
            errored = last.find(error_marker) != std::wstring::npos;
            break;
        }
        Sleep(100);
    }
    if (!WaitServiceStopped(r, 20000)) {
        SERVICE_STATUS status{};
        ControlService(r.service.value, SERVICE_CONTROL_STOP, &status);
        WaitServiceStopped(r, 10000);
    }
    if (errored) {
        const std::wstring text = ReadFile(report);
        const size_t at = text.find(error_marker);
        if (at == std::wstring::npos) {
            *failure = L"mode " + mode + L" reported an error but the report could not be re-read";
        } else {
            const size_t end = text.find_first_of(L"\r\n", at);
            *failure = text.substr(at, end == std::wstring::npos ? std::wstring::npos : end - at);
        }
        return false;
    }
    if (!done) {
        *failure = L"timed out or stopped without completion marker for mode " + mode;
        return false;
    }
    return true;
}
static void CreateDirectoryWithSddl(const std::wstring& path, const std::wstring& sddl, const char* what) {
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor.value, nullptr), what);
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor.value;
    Check(CreateDirectoryW(path.c_str(), &attributes), what);
}
static std::wstring EnvironmentValue(const wchar_t* name) {
    const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0) return L"";
    std::vector<wchar_t> buffer(needed + 1, L'\0');
    const DWORD got = GetEnvironmentVariableW(name, buffer.data(), static_cast<DWORD>(buffer.size()));
    return std::wstring(buffer.data(), got);
}
static bool PathGone(const std::wstring& path) {
    SetLastError(ERROR_SUCCESS);
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return false;
    const DWORD gle = GetLastError();
    return gle == ERROR_FILE_NOT_FOUND || gle == ERROR_PATH_NOT_FOUND;
}
static void RemoveTree(const std::wstring& path, const wchar_t* label, std::vector<std::string>& failures) {
    if (path.empty()) return;
    std::error_code ec;
    std::filesystem::remove_all(std::filesystem::path(path), ec);
    if (!PathGone(path)) failures.push_back("cleanup: " + ToNarrow(label) + " still exists at " + ToNarrow(path) +
        (ec ? "; " + ec.message() : std::string()));
    else Out(std::wstring(L"cleanup-verified: ") + label + L" removed");
}
static std::wstring FileIntegrityLabelText(const std::wstring& path, bool* valid) {
    *valid = false;
    PACL sacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const DWORD status = GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT,
        SACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION,
        nullptr, nullptr, nullptr, &sacl, &descriptor);
    if (status != ERROR_SUCCESS) {
        if (descriptor) LocalFree(descriptor);
        return L"unavailable;status=" + std::to_wstring(status);
    }
    if (!sacl || !IsValidAcl(sacl)) {
        if (descriptor) LocalFree(descriptor);
        return L"missing-or-invalid-sacl";
    }
    std::wstring result = L"no-mandatory-label";
    bool found = false;
    for (DWORD i = 0; i < sacl->AceCount; ++i) {
        void* raw = nullptr;
        if (!GetAce(sacl, i, &raw) || !raw) continue;
        const auto* header = static_cast<const ACE_HEADER*>(raw);
        if (header->AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE) continue;
        if (found) {
            result = L"multiple-mandatory-label-aces";
            *valid = false;
            break;
        }
        found = true;
        if (header->AceSize < offsetof(SYSTEM_MANDATORY_LABEL_ACE, SidStart) + 12) {
            result = L"truncated-mandatory-label-ace";
            break;
        }
        const auto* label = static_cast<const SYSTEM_MANDATORY_LABEL_ACE*>(raw);
        const std::wstring sid = SidTextSafe(reinterpret_cast<PSID>(const_cast<DWORD*>(&label->SidStart)));
        const bool low = sid == L"S-1-16-4096";
        const bool no_write_up = label->Mask == SYSTEM_MANDATORY_LABEL_NO_WRITE_UP;
        const DWORD inherit_flags = OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE;
        const bool inheritable = (header->AceFlags & inherit_flags) == inherit_flags;
        *valid = low && no_write_up && inheritable;
        result = L"sid=" + sid + L";mask=0x" + Hex(label->Mask) + L";flags=0x" + Hex(header->AceFlags) +
            L";low=" + (low ? L"1" : L"0") + L";no-write-up=" + (no_write_up ? L"1" : L"0") +
            L";inheritable=" + (inheritable ? L"1" : L"0");
    }
    if (descriptor) LocalFree(descriptor);
    return result;
}

static void CleanupRun(MatrixRun& r, std::vector<std::string>& failures) {
    const bool service_owned_by_run = r.service.value != nullptr;
    bool service_stopped = true;
    auto ensure_service_stopped = [&]() -> bool {
        if (!r.service.value) return true;
        SERVICE_STATUS status{};
        if (!QueryServiceStatus(r.service.value, &status)) {
            failures.push_back("cleanup: QueryServiceStatus failed gle=" + std::to_string(GetLastError()));
            return false;
        }
        if (status.dwCurrentState != SERVICE_STOPPED) {
            if (!ControlService(r.service.value, SERVICE_CONTROL_STOP, &status)) {
                const DWORD error = GetLastError();
                if (error != ERROR_SERVICE_NOT_ACTIVE)
                    failures.push_back("cleanup: ControlService(STOP) failed gle=" + std::to_string(error));
            }
        }
        if (!WaitServiceStopped(r, 10000)) {
            failures.push_back("cleanup: disposable service did not reach SERVICE_STOPPED; preserving its directories and profile");
            return false;
        }
        return true;
    };

    if (r.service.value) service_stopped = ensure_service_stopped();

    if (service_stopped && r.service.value && r.profile_created_by_run && !r.profile_deleted) {
        std::wstring failure;
        try {
            SetSidType(r, SERVICE_SID_TYPE_NONE);
            if (RunMode(r, L"delete-profile", r.report_dir + L"\\cleanup.txt", 30000, &failure)) {
                r.profile_deleted = true;
                Out(L"cleanup-verified: matrix AppContainer profile created by this run was deleted and its folder no longer resolves");
            } else failures.push_back("cleanup: profile deletion failed: " + ToNarrow(failure));
        } catch (const std::exception& error) {
            failures.push_back(std::string("cleanup: profile deletion threw: ") + error.what());
        }
        service_stopped = ensure_service_stopped();
    }

    if (service_stopped && r.service.value) {
        SetLastError(ERROR_SUCCESS);
        if (!DeleteService(r.service.value) && GetLastError() != ERROR_SERVICE_MARKED_FOR_DELETE)
            failures.push_back("cleanup: DeleteService failed gle=" + std::to_string(GetLastError()));
        r.service.CloseChecked("CloseServiceHandle(token matrix service)");
    } else if (r.service.value) {
        // Keep the service and its backing paths intact if Windows would not stop it.
        r.service.CloseChecked("CloseServiceHandle(token matrix service retained for safety)");
    }

    if (service_stopped && r.manager.value && !r.name.empty()) {
        bool gone = false;
        for (int attempt = 0; attempt < 50 && !gone; ++attempt) {
            SetLastError(ERROR_SUCCESS);
            SC_HANDLE probe = OpenServiceW(r.manager.value, r.name.c_str(), SERVICE_QUERY_STATUS);
            if (!probe && GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST) gone = true;
            else { if (probe) CloseServiceHandle(probe); Sleep(100); }
        }
        if (gone) { r.service_deleted = true; Out(L"cleanup-verified: disposable service deleted and no longer present"); }
        else failures.push_back("cleanup: disposable service still present in the SCM database");
    }

    const bool service_fully_removed = !service_owned_by_run || r.service_deleted;
    if (service_stopped && service_fully_removed && r.staging_parent_created)
        RemoveTree(r.staging_parent, L"staging directory", failures);
    if (service_stopped && service_fully_removed && r.report_dir_created && !r.preserve_report_dir)
        RemoveTree(r.report_dir, L"report directory", failures);
    else if (r.report_dir_created && (r.preserve_report_dir || !service_stopped || !service_fully_removed))
        Out(L"RECOVERY DATA PRESERVED: original station descriptor and diagnostic reports remain at " + r.report_dir);
    if (r.staging_parent_created && (!service_stopped || !service_fully_removed))
        Out(L"SAFETY: staging directory retained because the disposable service was not confirmed stopped and removed: " + r.staging_parent);
}

struct Row {
    std::vector<std::wstring> f;   // mxsum fields
};
static std::wstring Cell(const std::wstring& s) {
    std::wstring out;
    for (wchar_t c : s) out += (c == L'|') ? L'/' : c;
    return out;
}
static bool RowStageIs(const std::vector<Row>& rows, wchar_t phase, const std::wstring& id, wchar_t stage, bool* found) {
    for (const auto& row : rows)
        if (row.f.size() >= 11 && !row.f[1].empty() && row.f[1][0] == phase && row.f[2] == id) {
            *found = true;
            return row.f[6].size() == 1 && row.f[6][0] == stage;
        }
    *found = false;
    return false;
}
static wchar_t RowStage(const std::vector<Row>& rows, wchar_t phase, const std::wstring& id) {
    for (const auto& row : rows)
        if (row.f.size() >= 11 && !row.f[1].empty() && row.f[1][0] == phase && row.f[2] == id && !row.f[6].empty()) return row.f[6][0];
    return L'x';
}
static std::wstring RowAcText(const std::vector<Row>& rows, wchar_t phase, const std::wstring& id) {
    for (const auto& row : rows)
        if (row.f.size() >= 11 && !row.f[1].empty() && row.f[1][0] == phase && row.f[2] == id) return row.f[5] + L" / " + row.f[7];
    return L"not available";
}

int Orchestrate(const std::wstring& fixture_argument) {
    MatrixRun run;
    std::vector<std::string> failures;
    std::vector<Row> rows;
    std::wstring invalid_reason;
    bool comparison_valid = false;
    bool controls_ok = false;
    std::wstring report_a_text, report_b_text;
    std::wstring phase_root_labels[2];
    Out(L"=== token-composition diagnostic matrix ===");
    Out(L"NO SIMULATED RESULT IN THIS MATRIX IS A RESTRICTED-SERVICE SECURITY PROOF. The authoritative proof is the previous workflow step.");
    try {
        std::vector<wchar_t> module(32768, L'\0');
        const DWORD module_length = GetModuleFileNameW(nullptr, module.data(), static_cast<DWORD>(module.size()));
        if (module_length == 0 || module_length >= module.size()) throw std::runtime_error("GetModuleFileNameW failed (token matrix)");
        run.executable.assign(module.data(), module_length);
        run.fixture = fixture_argument;
        if (GetFileAttributesW(run.fixture.c_str()) == INVALID_FILE_ATTRIBUTES)
            throw std::runtime_error("AppContainer fixture executable is missing (token matrix)");
        const std::wstring unique = std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount() % 1000000);
        run.name = L"midSundayMatrix_" + unique;
        run.profile_name = L"com.midsunday.matrix." + unique;
        const std::wstring temp = EnvironmentValue(L"RUNNER_TEMP").empty() ? EnvironmentValue(L"TEMP") : EnvironmentValue(L"RUNNER_TEMP");
        const std::wstring program_data = EnvironmentValue(L"ProgramData");
        if (temp.empty() || program_data.empty()) throw std::runtime_error("TEMP/ProgramData environment variables are unavailable");
        run.report_dir = temp + L"\\" + run.name;
        run.staging_parent = program_data + L"\\" + run.name;
        Out(L"disposable-names: service=" + run.name + L"; profile=" + run.profile_name);

        run.manager.value = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
        Check(run.manager.value != nullptr, "OpenSCManagerW(token matrix)");
        const std::wstring first_binary = BinaryPath(run, L"provision", run.report_dir + L"\\provision.txt");
        run.service.value = CreateServiceW(run.manager.value, run.name.c_str(), run.name.c_str(),
            SERVICE_CHANGE_CONFIG | SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS | SERVICE_START | SERVICE_STOP | DELETE,
            SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, first_binary.c_str(),
            nullptr, nullptr, nullptr, L"NT AUTHORITY\\LocalService", nullptr);
        Check(run.service.value != nullptr, "CreateServiceW(token matrix LocalService)");
        run.service_sid = LookupServiceSid(run.name);
        Out(L"service-sid=" + run.service_sid);
        CreateDirectoryWithSddl(run.report_dir, L"D:P(A;OICI;FA;;;LS)(A;OICI;FA;;;" + run.service_sid + L")(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)",
            "CreateDirectoryW(token matrix report directory)");
        run.report_dir_created = true;

        std::wstring failure;
        const std::wstring provision_report_path = run.report_dir + L"\\provision.txt";
        const bool provision_ok = RunMode(run, L"provision", provision_report_path, 60000, &failure);
        const std::wstring provision_report = ReadFile(provision_report_path);
        run.profile_created_by_run = ReadValue(provision_report, L"mx.profile-created") == L"1";
        if (!provision_ok) throw std::runtime_error("provision failed: " + ToNarrow(failure));
        if (!run.profile_created_by_run) throw std::runtime_error("provision did not confirm that this run created its profile");
        run.package_sid = ReadValue(provision_report, L"mx.package-sid");
        if (run.package_sid.empty()) throw std::runtime_error("provision report omitted the package SID");
        CreateDirectoryWithSddl(run.staging_parent,
            L"D:P(A;OICI;FA;;;LS)(A;OICI;FA;;;" + run.service_sid + L")(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;;0x1200A9;;;" + run.package_sid + L")",
            "CreateDirectoryW(token matrix staging parent)");
        run.staging_parent_created = true;
        // Stage the fixture exactly as the authoritative proof does: copy it into protected staging and
        // grant the AppContainer package SID read+execute (the runner's temp directory is not readable by it).
        EnableRestorePrivilege();
        EnableSecurityPrivilegeForHarness();
        ScopedTokenHandle harness_token;
        Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &harness_token.value), "OpenProcessToken(token matrix harness identity)");
        const std::wstring harness_sid = TokenUserSid(harness_token.value);
        harness_token.CloseChecked("CloseHandle(token matrix harness identity token)");
        const std::wstring staged_fixture = run.staging_parent + L"\\appcontainer-fixture.exe";
        Check(CopyFileW(run.fixture.c_str(), staged_fixture.c_str(), TRUE), "CopyFileW(token matrix fixture into protected staging)");
        SetAndVerifyAppContainerExecutableFileSecurity(staged_fixture, run.service_sid, harness_sid, run.package_sid);
        run.fixture = staged_fixture;
        Out(L"fixture staged with the authoritative proof's executable ACL: " + staged_fixture);

        for (int phase_index = 0; phase_index < 2; ++phase_index) {
            const wchar_t phase = phase_index == 0 ? L'A' : L'B';
            const std::wstring phase_text(1, phase);
            const std::wstring report = run.report_dir + L"\\phase" + phase_text + L".txt";
            const DWORD target = phase == L'A' ? SERVICE_SID_TYPE_UNRESTRICTED : SERVICE_SID_TYPE_RESTRICTED;
            bool prepared = false;
            try {
                const std::wstring phase_root = run.staging_parent + L"\\matrix-private-" + phase_text;
                const std::wstring root_sddl = L"D:P(A;OICI;FA;;;LS)(A;OICI;FA;;;" + run.service_sid +
                    L")(A;OICI;FA;;;" + run.package_sid + L")(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)S:P(ML;OICI;NW;;;LW)";
                CreateDirectoryWithSddl(phase_root, root_sddl, "CreateDirectoryW(token matrix phase root with low-integrity label)");
                bool label_valid = false;
                phase_root_labels[phase_index] = FileIntegrityLabelText(phase_root, &label_valid);
                if (!label_valid)
                    throw std::runtime_error("phase root does not have the required inheritable Low-integrity NO_WRITE_UP label: " + ToNarrow(phase_root_labels[phase_index]));
                Out(L"verified phase-root integrity label " + phase_text + L": " + phase_root_labels[phase_index]);
                SetAndVerifySidType(run, SERVICE_SID_TYPE_NONE, L"bootstrap");
                prepared = RunMode(run, L"prepare-station", report, 60000, &failure);
                if (!prepared) throw std::runtime_error("prepare-station failed: " + ToNarrow(failure));
                SetAndVerifySidType(run, target, phase == L'A' ? L"phase-A UNRESTRICTED" : L"phase-B RESTRICTED");
                if (!RunMode(run, L"phase-" + phase_text, report, 240000, &failure))
                    throw std::runtime_error("phase " + ToNarrow(phase_text) + " failed: " + ToNarrow(failure));
            } catch (const std::exception& error) {
                failures.push_back(std::string("phase ") + ToNarrow(phase_text) + ": " + error.what());
            }
            // Always restore the station DACL from the persisted original when it was prepared.
            if (GetFileAttributesW((report + L".station-dacl.bin").c_str()) != INVALID_FILE_ATTRIBUTES) {
                try {
                    SetAndVerifySidType(run, SERVICE_SID_TYPE_NONE, L"restore");
                    if (RunMode(run, L"restore-station", report, 60000, &failure))
                        Out(L"cleanup-verified: station DACL restored and equals the saved original (phase " + phase_text + L")");
                    else {
                        run.preserve_report_dir = true;
                        failures.push_back("restore-station failed after phase " + ToNarrow(phase_text) + ": " + ToNarrow(failure));
                    }
                } catch (const std::exception& error) {
                    run.preserve_report_dir = true;
                    failures.push_back(std::string("restore-station threw after phase ") + ToNarrow(phase_text) + ": " + error.what());
                }
            }
        }
        report_a_text = ReadFile(run.report_dir + L"\\phaseA.txt");
        report_b_text = ReadFile(run.report_dir + L"\\phaseB.txt");
    } catch (const std::exception& error) {
        failures.push_back(std::string("orchestrator: ") + error.what());
    }

    // ---- analysis (before cleanup deletes the reports)
    for (const std::wstring* text : {&report_a_text, &report_b_text})
        for (const auto& line : SplitLines(*text))
            if (line.compare(0, 6, L"mxsum|") == 0) rows.push_back(Row{SplitFields(line)});
    if (!report_a_text.empty() && !report_b_text.empty()) {
        const wchar_t* keys[] = {L"mx.service-sid", L"mx.package-sid", L"mx.acl.station", L"mx.acl.desktop", L"mx.acl.staging"};
        comparison_valid = true;
        for (const wchar_t* key : keys) {
            const std::wstring a = ReadValue(report_a_text, key), b = ReadValue(report_b_text, key);
            if (a.empty() || b.empty() || a != b) {
                comparison_valid = false;
                invalid_reason += std::wstring(key) + L" differs or is missing between phases; ";
            }
        }
        if (comparison_valid && ReadValue(report_a_text, L"mx.service-sid") != run.service_sid)
            { comparison_valid = false; invalid_reason += L"service SID does not match the SCM-resolved SID; "; }
        if (phase_root_labels[0].empty() || phase_root_labels[1].empty() || phase_root_labels[0] != phase_root_labels[1]) {
            comparison_valid = false;
            invalid_reason += L"phase-root mandatory integrity labels differ or are missing; ";
        }
    } else {
        invalid_reason = L"a phase report is missing";
    }
    {
        bool f1 = false, f2 = false;
        const bool c1 = RowStageIs(rows, L'A', L"S0-direct", L'-', &f1);
        const bool c2 = RowStageIs(rows, L'A', L"S1-dup", L'-', &f2);
        controls_ok = f1 && f2 && c1 && c2;
        // The ordinary twins of the two independent controls must also have passed.
        for (const auto& row : rows)
            if (row.f.size() >= 11 && !row.f[1].empty() && row.f[1][0] == L'A' && (row.f[2] == L"S0-direct" || row.f[2] == L"S1-dup"))
                if (!(row.f[8].size() == 1 && row.f[8][0] == L'-')) controls_ok = false;
    }

    // ---- cleanup with verification
    try { CleanupRun(run, failures); } catch (const std::exception& error) { failures.push_back(std::string("cleanup threw: ") + error.what()); }

    // ---- output: console and job summary
    std::wstring md;
    md += L"## Token-composition diagnostic matrix\n\n";
    md += L"**SIMULATED RESULTS ARE NOT A SECURITY PROOF.** The authoritative restricted-service proof is the previous workflow step. Case R below is the SCM-created token, reported for comparison only.\n\n";
    md += L"- Same disposable service and service SID in both phases: `" + run.service_sid + L"`\n";
    md += std::wstring(L"- Comparison validity (SID and station/desktop/staging DACLs identical across phases): **") + (comparison_valid ? L"VALID" : L"INVALID") + L"**" +
        (comparison_valid ? L"" : L" (" + invalid_reason + L")") + L"\n";
    md += std::wstring(L"- Controls S0, S1, S2 (and their ordinary twins): **") + (controls_ok ? L"PASS" : L"FAIL") + L"**\n";
    md += L"- Phase-root Low-integrity NO_WRITE_UP labels: `" + Cell(phase_root_labels[0]) + L"` / `" + Cell(phase_root_labels[1]) + L"`\n\n";
    md += L"| Phase | Case | Kind | Token / recipe | Token stage T | AppContainer launch | Ordinary twin | File self-test |\n|---|---|---|---|---|---|---|---|\n";
    Out(L"--- results (phase|case|kind|T|AppContainer launch|ordinary twin|self-test) ---");
    for (const auto& row : rows) {
        if (row.f.size() < 11) continue;
        md += L"| " + row.f[1] + L" | " + Cell(row.f[2]) + L" | " + Cell(row.f[3]) + L" | " + Cell(row.f[4]) + L" | " + Cell(row.f[5]) + L" | " +
            Cell(row.f[7]) + L" | " + Cell(row.f[9]) + L" | " + Cell(row.f[10]) + L" |\n";
        Out(row.f[1] + L" | " + row.f[2] + L" | " + row.f[3] + L" | " + row.f[5] + L" | " + row.f[7] + L" | " + row.f[9] + L" | " + row.f[10]);
    }
    bool have_cmax = false, have_m5 = false, have_r = false;
    const bool cmax_ok = RowStageIs(rows, L'A', L"Cmax", L'-', &have_cmax);
    (void)RowStageIs(rows, L'A', L"M5-full", L'-', &have_m5);
    const bool r_ok = RowStageIs(rows, L'B', L"R-direct", L'-', &have_r);
    std::wstring guide;
    if (!comparison_valid || !controls_ok) {
        guide += L"- Conclusions withheld: the comparison is invalid or a control failed, so no result above can be interpreted.\n";
    } else {
        if (have_cmax && cmax_ok)
            guide += L"- Cmax: a write-restricted token launched the fixture as an AppContainer in this service context (same account, session and integrity), on this Windows build. This is evidence that such a token can work here. It says nothing about whether the SCM-created token (case R) or the restricted-service proof passes.\n";
        else if (have_cmax)
            guide += L"- Cmax: the Cmax-derived write-restricted token did not complete the AppContainer launch (" + RowAcText(rows, L'A', L"Cmax") +
                L"). This does NOT by itself show that restricted-token behaviour is the cause, or that the documented API combination is impossible. Other possibilities: objects not covered by the file self-tests, conditional ACEs or claims, differences between a derived and an SCM-created token, kernel-side handling, or the fixture. Further evidence is required before any stronger claim.\n";
        if (have_m5 && have_r) {
            const wchar_t m5_stage = RowStage(rows, L'A', L"M5-full");
            const wchar_t r_stage = RowStage(rows, L'B', L"R-direct");
            if (m5_stage == r_stage)
                guide += L"- M5 and R (simulated vs SCM-created) ended at the same stage. This supports, but does not prove, that the derived list mimics the SCM token for this question.\n";
            else
                guide += L"- UNRESOLVED: simulated M5 and the SCM-created token R ended at different stages. Compare their token snapshots for differences; no conclusion is drawn.\n";
        }
        guide += std::wstring(L"- R (SCM-created restricted token, informational here): ") + (have_r ? (r_ok ? L"launched" : L"did not complete the AppContainer launch") : L"not available") +
            L". The authoritative proof remains the previous workflow step.\n";
    }
    md += L"\n### Conclusion guide (fixed wording)\n" + guide;
    Out(L"--- conclusion guide ---\n" + guide);
    md += L"\n### Cleanup verification\n";
    if (failures.empty()) md += L"All disposable resources verified removed (service, AppContainer profile, directories, station DACL restored).\n";
    else for (const auto& failure : failures) md += L"- FAILURE: " + FromUtf8Ascii(failure.c_str()) + L"\n";
    md += L"\n_No simulated result in this matrix is a restricted-service security proof._\n";

    Out(L"::group::full per-case reports (token snapshots, API results, self-tests), phase A");
    Out(report_a_text);
    Out(L"::endgroup::");
    Out(L"::group::full per-case reports (token snapshots, API results, self-tests), phase B");
    Out(report_b_text);
    Out(L"::endgroup::");
    const std::wstring summary_path = EnvironmentValue(L"GITHUB_STEP_SUMMARY");
    if (!summary_path.empty()) {
        std::ofstream summary(std::filesystem::path(summary_path), std::ios::app);
        if (summary) summary << ToNarrow(md) << "\n";
        else failures.push_back("could not append to GITHUB_STEP_SUMMARY");
    }
    for (const auto& failure : failures) Out(L"FAILURE: " + FromUtf8Ascii(failure.c_str()));
    // Exit code reflects ONLY: invalid comparison, failed controls, cleanup/harness failures.
    // It never reflects a simulated result or the outcome of case R.
    const bool ok = failures.empty() && comparison_valid && controls_ok;
    Out(std::wstring(L"=== matrix harness status: ") + (ok ? L"OK" : L"FAILED") + L" (this status is not a security result) ===");
    Out(L"NO SIMULATED RESULT IN THIS MATRIX IS A RESTRICTED-SERVICE SECURITY PROOF.");
    return ok ? 0 : 1;
}

}  // namespace token_matrix

// File-scope entry points declared (static) near the top of service_probe.cpp.
static void TokenMatrixServiceMain() { token_matrix::RunServiceMode(); }
static int TokenMatrixOrchestrator(const std::wstring& fixture) { return token_matrix::Orchestrate(fixture); }
static int TokenMatrixParseMode(const std::wstring& argument) { return token_matrix::ParseMode(argument); }
