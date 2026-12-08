#include "windows_tunnel.h"
#include "third_party/wintun.h"
#include <fwpmu.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <sddl.h>
#include <aclapi.h>
#include <shlobj.h>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <array>
#include <cstring>
#include <vector>

namespace AriVpnClient::Service {
namespace {
// Documented WFP SDK identifiers. Some MinGW SDKs omit their declarations.
const GUID Provider{0xc620efac,0x24ee,0x4d39,{0x98,0xcf,0xe9,0xc0,0x7d,0x6a,0x83,0x42}};
const GUID Sublayer{0x914eb04c,0xcfb8,0x44b7,{0x9c,0x3e,0x9b,0x73,0x42,0x4f,0x10,0x66}};
const GUID Connect4{0xc38d57d1,0x05a7,0x4c33,{0x90,0x4f,0x7f,0xbc,0xee,0xe6,0x0e,0x82}};
const GUID Connect6{0x4a72393b,0x319f,0x44bc,{0x84,0xc3,0xba,0x54,0xdc,0xb3,0xb6,0xb4}};
const GUID Receive4{0xe1cd9fe7,0xf4b5,0x4273,{0x96,0xc0,0x59,0x2e,0x48,0x7b,0x86,0x50}};
const GUID Receive6{0xa3b42c97,0x9f04,0x4672,{0xb8,0x7e,0xce,0xe9,0xc4,0x83,0x25,0x7f}};
const GUID Flags{0x632ce23b,0x5167,0x435c,{0x86,0xd7,0xe9,0x03,0x68,0x4a,0xa8,0x0c}};
const GUID LocalInterface{0x4cd62a49,0x59c3,0x4969,{0xb7,0xf3,0xbd,0xa5,0xd3,0x28,0x90,0xa4}};
const GUID NextInterface{0x93ae8f5b,0x7f6f,0x4719,{0x98,0xc8,0x14,0xe9,0x74,0x29,0xef,0x04}};
const GUID ArrivalInterface{0x618a9b6d,0x386b,0x4136,{0xad,0x6e,0xb5,0x15,0x87,0xcf,0xb1,0xcd}};
const GUID RemoteAddress{0xb235ae9a,0x1d64,0x49b8,{0xa4,0x4c,0x5f,0xf3,0xd9,0x09,0x50,0x45}};
const GUID Protocol{0x3971ef2b,0x623e,0x4f9a,{0x8c,0xb1,0x6e,0x79,0xb8,0x06,0xb9,0xa7}};
const GUID RemotePort{0xc35a604d,0xd22b,0x4e1a,{0x91,0xb4,0x68,0xf6,0x74,0xee,0x67,0x4b}};
const GUID LocalPort{0x0c1ba1af,0x5765,0x453f,{0xaf,0x22,0xa8,0xf7,0x91,0xac,0x77,0x5b}};
const GUID AppId{0xd78e1e87,0x8644,0x4ea5,{0x94,0x37,0xd8,0x09,0xec,0xef,0xc9,0x71}};
const GUID UserId{0xaf043a0a,0xb34d,0x4f86,{0x97,0x9c,0xc9,0x03,0x71,0xaf,0x6e,0x66}};
constexpr UINT32 Persistent = 1;

FWPM_FILTER_CONDITION0 Number(const GUID &key, FWP_DATA_TYPE type, quint64 value) {
    auto c = FWPM_FILTER_CONDITION0{};
    c.fieldKey = key; c.matchType = FWP_MATCH_EQUAL; c.conditionValue.type = type;
    if (type == FWP_UINT8) c.conditionValue.uint8 = UINT8(value);
    else if (type == FWP_UINT16) c.conditionValue.uint16 = UINT16(value);
    else if (type == FWP_UINT32) c.conditionValue.uint32 = UINT32(value);
    return c;
}
FWPM_FILTER_CONDITION0 Luid(const GUID &key, UINT64 *value) {
    auto c = Number(key, FWP_UINT64, 0); c.conditionValue.uint64 = value; return c;
}
bool NoReparse(const QString &path) {
    auto part = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    while (!part.isEmpty()) {
        const auto attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(part.utf16()));
        if (attributes == INVALID_FILE_ATTRIBUTES || attributes & FILE_ATTRIBUTE_REPARSE_POINT) return false;
        const auto parent = QFileInfo(part).dir().absolutePath();
        if (parent == part) break;
        part = parent;
    }
    return true;
}
}

bool VerifiedFile(const QString &path, const QByteArray &expected, qint64 maximum) {
    if (!NoReparse(path)) return false;
    auto f = QFile(path);
    return f.open(QIODevice::ReadOnly) && f.size() <= maximum
        && QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex() == expected;
}

bool TrustedServiceInstallation(const QString &executable) {
    PWSTR programFiles = nullptr;
    if (SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &programFiles) != S_OK) return false;
    const auto expected = QDir(QString::fromWCharArray(programFiles)).filePath(QStringLiteral("AriVPN/AriVPNService.exe"));
    CoTaskMemFree(programFiles);
    return QDir::cleanPath(executable).compare(expected, Qt::CaseInsensitive) == 0 && NoReparse(executable);
}

bool ProtectedServiceDirectory(const QString &directory) {
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:SYG:SYD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)",
        SDDL_REVISION_1, &descriptor, nullptr)) return false;
    auto attributes = SECURITY_ATTRIBUTES{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
    const auto created = CreateDirectoryW(reinterpret_cast<LPCWSTR>(directory.utf16()), &attributes);
    auto ok = (created || GetLastError() == ERROR_ALREADY_EXISTS) && NoReparse(directory);
    if (ok && !created) {
        PSID owner = nullptr; PSECURITY_DESCRIPTOR existing = nullptr;
        auto system = std::array<BYTE, SECURITY_MAX_SID_SIZE>{}; auto admin = system;
        DWORD systemSize = DWORD(system.size()), adminSize = DWORD(admin.size());
        ok = CreateWellKnownSid(WinLocalSystemSid, nullptr, system.data(), &systemSize)
            && CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, admin.data(), &adminSize)
            && GetNamedSecurityInfoW(const_cast<LPWSTR>(reinterpret_cast<LPCWSTR>(directory.utf16())), SE_FILE_OBJECT,
                OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr, nullptr, &existing) == ERROR_SUCCESS
            && (EqualSid(owner, system.data()) || EqualSid(owner, admin.data()));
        if (existing) LocalFree(existing);
    }
    if (ok) {
        // Only this fixed service directory is ever modified; no IPC path enters here.
        ok = SetFileSecurityW(reinterpret_cast<LPCWSTR>(directory.utf16()),
            DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, descriptor);
    }
    LocalFree(descriptor);
    return ok;
}

struct WindowsTunnel::Impl {
    HMODULE library = nullptr;
    WINTUN_CREATE_ADAPTER_FUNC *create = nullptr;
    WINTUN_CLOSE_ADAPTER_FUNC *close = nullptr;
    WINTUN_GET_ADAPTER_LUID_FUNC *getLuid = nullptr;
    WINTUN_ADAPTER_HANDLE adapter = nullptr;
    HANDLE engine = nullptr;
    NET_LUID luid{};
    QString error;

    bool add(const GUID &layer, const wchar_t *name, FWP_ACTION_TYPE action, UINT8 weight,
             QList<FWPM_FILTER_CONDITION0> conditions) {
        auto f = FWPM_FILTER0{};
        f.displayData.name = const_cast<LPWSTR>(name); f.layerKey = layer; f.subLayerKey = Sublayer;
        f.providerKey = const_cast<GUID *>(&Provider); f.flags = Persistent;
        f.weight.type = FWP_UINT8; f.weight.uint8 = weight;
        f.action.type = action; f.numFilterConditions = UINT32(conditions.size()); f.filterCondition = conditions.data();
        return FwpmFilterAdd0(engine, &f, nullptr, nullptr) == ERROR_SUCCESS;
    }
    bool filters(QList<UINT64> &ids, bool *disabled = nullptr) const {
        auto t = FWPM_FILTER_ENUM_TEMPLATE0{}; t.providerKey = const_cast<GUID *>(&Provider);
        t.enumType = FWP_FILTER_ENUM_FULLY_CONTAINED; t.actionMask = 0xffffffff;
        t.flags = FWP_FILTER_ENUM_FLAG_INCLUDE_DISABLED;
        // A non-null template names a specific layer. Do not rely on GUID_NULL
        // acting as an undocumented wildcard when deciding whether protection
        // exists or when removing persistent (including disabled) filters.
        for (const auto &layer : {Connect4, Connect6, Receive4, Receive6}) {
            t.layerKey = layer;
            HANDLE enumeration = nullptr;
            if (FwpmFilterCreateEnumHandle0(engine, &t, &enumeration)) return false;
            bool ok = true;
            for (;;) {
                FWPM_FILTER0 **entries = nullptr; UINT32 count = 0;
                if (FwpmFilterEnum0(engine, enumeration, 512, &entries, &count)) { ok = false; break; }
                for (UINT32 i = 0; i < count; ++i) {
                    ids.push_back(entries[i]->filterId);
                    if (disabled && (entries[i]->flags & 0x20)) *disabled = true; // FWPM_FILTER_FLAG_DISABLED
                }
                FwpmFreeMemory0(reinterpret_cast<void **>(&entries));
                if (!count) break;
            }
            FwpmFilterDestroyEnumHandle0(engine, enumeration);
            if (!ok) return false;
        }
        return true;
    }
};

WindowsTunnel::WindowsTunnel() : _impl(std::make_unique<Impl>()) {}
WindowsTunnel::~WindowsTunnel() {
    removeAdapter();
    if (_impl->engine) FwpmEngineClose0(_impl->engine);
    if (_impl->library) FreeLibrary(_impl->library);
    // Deliberately do not release persistent filters on destructor or crash.
}
QString WindowsTunnel::error() const { return _impl->error; }
bool WindowsTunnel::initialize(const QString &directory) {
    if (FwpmEngineOpen0(nullptr, RPC_C_AUTHN_WINNT, nullptr, nullptr, &_impl->engine)) return false;
    const auto path = QDir(directory).filePath(QStringLiteral("wintun.dll"));
    if (!VerifiedFile(path, "e5da8447dc2c320edc0fc52fa01885c103de8c118481f683643cacc3220dafce", 1048576)) return false;
    _impl->library = LoadLibraryExW(reinterpret_cast<LPCWSTR>(path.utf16()), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!_impl->library) return false;
    _impl->create = reinterpret_cast<WINTUN_CREATE_ADAPTER_FUNC *>(GetProcAddress(_impl->library, "WintunCreateAdapter"));
    _impl->close = reinterpret_cast<WINTUN_CLOSE_ADAPTER_FUNC *>(GetProcAddress(_impl->library, "WintunCloseAdapter"));
    _impl->getLuid = reinterpret_cast<WINTUN_GET_ADAPTER_LUID_FUNC *>(GetProcAddress(_impl->library, "WintunGetAdapterLUID"));
    return _impl->create && _impl->close && _impl->getLuid;
}
WindowsTunnel::Guard WindowsTunnel::guard() const {
    if (!_impl->engine) return Guard::Unknown;
    auto ids = QList<UINT64>(); bool disabled = false;
    if (!_impl->filters(ids, &disabled) || disabled) return Guard::Unknown;
    return ids.isEmpty() ? Guard::Clear : Guard::Present;
}
bool WindowsTunnel::blocked() const { return guard() != Guard::Clear; }
bool WindowsTunnel::createAdapter() {
    GUID guid{};
    const auto text = QStringLiteral("{") + QString::fromLatin1(kAdapterGuid) + u'}';
    if (_impl->adapter || CLSIDFromString(reinterpret_cast<LPCOLESTR>(text.utf16()), &guid) != S_OK) return false;
    _impl->adapter = _impl->create(kAdapter, L"AriVPN", &guid);
    if (!_impl->adapter) return false;
    _impl->getLuid(_impl->adapter, &_impl->luid);
    return true;
}
void WindowsTunnel::removeAdapter() {
    if (_impl->adapter) _impl->close(_impl->adapter);
    _impl->adapter = nullptr;
}

QString WindowsTunnel::physicalInterface(const QHostAddress &endpoint) const {
    auto destination = SOCKADDR_INET{};
    if (endpoint.protocol() == QAbstractSocket::IPv4Protocol) {
        destination.Ipv4.sin_family = AF_INET; destination.Ipv4.sin_addr.s_addr = htonl(endpoint.toIPv4Address());
    } else {
        destination.Ipv6.sin6_family = AF_INET6;
        const auto address = endpoint.toIPv6Address(); std::memcpy(&destination.Ipv6.sin6_addr, address.c, 16);
    }
    auto route = MIB_IPFORWARD_ROW2{}; auto source = SOCKADDR_INET{};
    if (GetBestRoute2(nullptr, 0, nullptr, &destination, 0, &route, &source)) return {};
    auto iface = MIB_IF_ROW2{}; iface.InterfaceLuid = route.InterfaceLuid;
    if (GetIfEntry2(&iface) || iface.Type == IF_TYPE_SOFTWARE_LOOPBACK || iface.OperStatus != IfOperStatusUp) return {};
    for (const auto family : {AF_INET, AF_INET6}) {
        auto ip = MIB_IPINTERFACE_ROW{}; InitializeIpInterfaceEntry(&ip);
        ip.Family = ADDRESS_FAMILY(family); ip.InterfaceLuid = route.InterfaceLuid;
        const auto status = GetIpInterfaceEntry(&ip);
        if (status == ERROR_NOT_FOUND) continue;
        if (status || ip.ForwardingEnabled || ip.WeakHostSend) return {};
    }
    return QString::fromWCharArray(iface.Alias);
}

bool WindowsTunnel::arm(const QString &corePath, const QHostAddress &endpoint, quint16 port, const QStringList &prefixes, bool replaceExisting) {
    const auto expected = replaceExisting ? Guard::Present : Guard::Clear;
    if (!_impl->adapter || guard() != expected || FwpmTransactionBegin0(_impl->engine, 0)) return false;
    auto ok = true;
    if (replaceExisting) {
        auto ids = QList<UINT64>(); bool disabled = false;
        ok = _impl->filters(ids, &disabled) && !disabled && !ids.isEmpty();
        for (const auto id : ids) if (ok && FwpmFilterDeleteById0(_impl->engine, id)) ok = false;
        // Deletions remain invisible until the complete new policy commits.
        if (!ok) { FwpmTransactionAbort0(_impl->engine); return false; }
    }
    auto provider = FWPM_PROVIDER0{}; provider.providerKey = Provider; provider.flags = Persistent;
    provider.displayData.name = const_cast<LPWSTR>(L"AriVPN persistent network guard");
    provider.serviceName = const_cast<LPWSTR>(kName);
    auto status = FwpmProviderAdd0(_impl->engine, &provider, nullptr);
    ok = status == ERROR_SUCCESS || status == FWP_E_ALREADY_EXISTS;
    auto sublayer = FWPM_SUBLAYER0{}; sublayer.subLayerKey = Sublayer; sublayer.flags = Persistent;
    sublayer.displayData.name = const_cast<LPWSTR>(L"AriVPN network guard"); sublayer.weight = 0xffff;
    sublayer.providerKey = const_cast<GUID *>(&Provider);
    if (ok) { status = FwpmSubLayerAdd0(_impl->engine, &sublayer, nullptr); ok = !status || status == FWP_E_ALREADY_EXISTS; }
    FWP_BYTE_BLOB *appId = nullptr;
    if (ok) ok = !FwpmGetAppIdFromFileName0(reinterpret_cast<LPCWSTR>(corePath.utf16()), &appId);
    auto self = Number(AppId, FWP_BYTE_BLOB_TYPE, 0); self.conditionValue.byteBlob = appId;
    PSECURITY_DESCRIPTOR dnsDescriptor = nullptr; ULONG dnsLength = 0;
    if (ok) ok = ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"O:SYG:SYD:(A;;CCRC;;;S-1-5-80-859482183-879914841-863379149-1145462774-2388618682)",
        SDDL_REVISION_1, &dnsDescriptor, &dnsLength);
    PSECURITY_DESCRIPTOR systemDescriptor = nullptr; ULONG systemLength = 0;
    if (ok) ok = ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:SYG:SYD:(A;;CCRC;;;SY)",
        SDDL_REVISION_1, &systemDescriptor, &systemLength);
    auto systemBlob = FWP_BYTE_BLOB{systemLength, static_cast<UINT8 *>(systemDescriptor)};
    auto systemUser = Number(UserId, FWP_SECURITY_DESCRIPTOR_TYPE, 0); systemUser.conditionValue.sd = &systemBlob;
    PSECURITY_DESCRIPTOR dhcpDescriptor = nullptr; ULONG dhcpLength = 0;
    DWORD sidSize = 0, domainSize = 0; SID_NAME_USE sidType{};
    LookupAccountNameW(nullptr, L"NT SERVICE\\Dhcp", nullptr, &sidSize, nullptr, &domainSize, &sidType);
    auto dhcpSid = QByteArray(int(sidSize), '\0'); auto domain = std::vector<wchar_t>(domainSize);
    LPWSTR sidString = nullptr;
    if (ok) ok = sidSize && LookupAccountNameW(nullptr, L"NT SERVICE\\Dhcp", dhcpSid.data(), &sidSize, domain.data(), &domainSize, &sidType)
        && ConvertSidToStringSidW(dhcpSid.data(), &sidString);
    if (ok) {
        const auto text = QStringLiteral("O:SYG:SYD:(A;;CCRC;;;") + QString::fromWCharArray(sidString) + u')';
        ok = ConvertStringSecurityDescriptorToSecurityDescriptorW(reinterpret_cast<LPCWSTR>(text.utf16()),
            SDDL_REVISION_1, &dhcpDescriptor, &dhcpLength);
    }
    if (sidString) LocalFree(sidString);
    auto dhcpBlob = FWP_BYTE_BLOB{dhcpLength, static_cast<UINT8 *>(dhcpDescriptor)};
    auto dhcpUser = Number(UserId, FWP_SECURITY_DESCRIPTOR_TYPE, 0); dhcpUser.conditionValue.sd = &dhcpBlob;
    auto dnsBlob = FWP_BYTE_BLOB{dnsLength, static_cast<UINT8 *>(dnsDescriptor)};
    auto dns = Number(UserId, FWP_SECURITY_DESCRIPTOR_TYPE, 0); dns.conditionValue.sd = &dnsBlob;
    for (int layer = 0; ok && layer < 4; ++layer) {
        const auto v6 = layer >= 2; const auto incoming = (layer % 2) != 0;
        const auto key = v6 ? (incoming ? Receive6 : Connect6) : (incoming ? Receive4 : Connect4);
        auto loop = Number(Flags, FWP_UINT32, FWP_CONDITION_FLAG_IS_LOOPBACK); loop.matchType = FWP_MATCH_FLAGS_ALL_SET;
        ok = _impl->add(key, L"AriVPN loopback", FWP_ACTION_PERMIT, 10, {loop})
            && _impl->add(key, L"AriVPN tunnel", FWP_ACTION_PERMIT, 10,
                {Luid(LocalInterface, &_impl->luid.Value), Luid(incoming ? ArrivalInterface : NextInterface, &_impl->luid.Value)});
        // Reverse packets can reauthorize on the original ALE layer without a
        // next-hop/arrival value. Keep them constrained to the local TUN LUID.
        auto reauth = Number(Flags, FWP_UINT32, FWP_CONDITION_FLAG_IS_REAUTHORIZE);
        reauth.matchType = FWP_MATCH_FLAGS_ALL_SET;
        if (ok) ok = _impl->add(key, L"AriVPN tunnel reauthorization", FWP_ACTION_PERMIT, 10,
            {Luid(LocalInterface, &_impl->luid.Value), Luid(incoming ? NextInterface : ArrivalInterface, &_impl->luid.Value), reauth});
        if (ok && !v6) ok = _impl->add(key, L"AriVPN DHCP", FWP_ACTION_PERMIT, 10,
            {dhcpUser, Number(Protocol, FWP_UINT8, IPPROTO_UDP), Number(LocalPort, FWP_UINT16, 68), Number(RemotePort, FWP_UINT16, 67)});
        if (ok && v6) {
            auto dhcp = QList<FWPM_FILTER_CONDITION0>{dhcpUser, Number(Protocol, FWP_UINT8, IPPROTO_UDP),
                Number(LocalPort, FWP_UINT16, 546), Number(RemotePort, FWP_UINT16, 547)};
            auto multicast = FWP_BYTE_ARRAY16{}; multicast.byteArray16[0] = 0xff; multicast.byteArray16[1] = 2;
            multicast.byteArray16[13] = 1; multicast.byteArray16[15] = 2;
            if (!incoming) { auto c = Number(RemoteAddress, FWP_BYTE_ARRAY16_TYPE, 0); c.conditionValue.byteArray16 = &multicast; dhcp.push_back(c); }
            ok = _impl->add(key, L"AriVPN DHCPv6", FWP_ACTION_PERMIT, 10, dhcp);
            for (const auto type : {130, 131, 132, 133, 134, 135, 136, 137, 143}) if (ok) ok = _impl->add(key,
                L"AriVPN IPv6 discovery", FWP_ACTION_PERMIT, 10, {Number(Protocol, FWP_UINT8, IPPROTO_ICMPV6),
                    Number(LocalPort, FWP_UINT16, type), Number(RemotePort, FWP_UINT16, 0)});
        }
        if (ok && !incoming) ok = _impl->add(key, L"AriVPN system DNS", FWP_ACTION_BLOCK, 5, {dns});
        for (const auto dnsPort : {53, 853}) if (ok) ok = _impl->add(key, L"AriVPN DNS", FWP_ACTION_BLOCK, 5,
            {Number(RemotePort, FWP_UINT16, dnsPort)});
        for (const auto &prefix : prefixes) {
            const auto subnet = QHostAddress::parseSubnet(prefix);
            if ((subnet.first.protocol() == QAbstractSocket::IPv6Protocol) != v6) continue;
            auto c = Number(RemoteAddress, v6 ? FWP_V6_ADDR_MASK : FWP_V4_ADDR_MASK, 0);
            auto v4 = FWP_V4_ADDR_AND_MASK{subnet.first.toIPv4Address(), (!v6 && subnet.second) ? UINT32(0xffffffffu << (32 - subnet.second)) : 0};
            auto v6mask = FWP_V6_ADDR_AND_MASK{};
            const auto bytes = subnet.first.toIPv6Address(); std::memcpy(v6mask.addr, bytes.c, 16); v6mask.prefixLength = UINT8(subnet.second);
            if (v6) c.conditionValue.v6AddrMask = &v6mask; else c.conditionValue.v4AddrMask = &v4;
            if (ok) ok = _impl->add(key, L"AriVPN protected destination", FWP_ACTION_BLOCK, 1, {c});
        }
        if (ok && !incoming && (endpoint.protocol() == QAbstractSocket::IPv6Protocol) == v6) {
            auto c = Number(RemoteAddress, v6 ? FWP_BYTE_ARRAY16_TYPE : FWP_UINT32, endpoint.toIPv4Address());
            auto bytes = FWP_BYTE_ARRAY16{}; const auto address = endpoint.toIPv6Address(); std::memcpy(bytes.byteArray16, address.c, 16);
            if (v6) c.conditionValue.byteArray16 = &bytes;
            ok = _impl->add(key, L"AriVPN encrypted uplink", FWP_ACTION_PERMIT, 15,
                {self, systemUser, c, Number(Protocol, FWP_UINT8, IPPROTO_TCP), Number(RemotePort, FWP_UINT16, port)});
        }
    }
    if (appId) FwpmFreeMemory0(reinterpret_cast<void **>(&appId));
    if (dnsDescriptor) LocalFree(dnsDescriptor);
    if (systemDescriptor) LocalFree(systemDescriptor);
    if (dhcpDescriptor) LocalFree(dhcpDescriptor);
    if (ok) ok = !FwpmTransactionCommit0(_impl->engine);
    if (!ok) FwpmTransactionAbort0(_impl->engine);
    return ok && guard() == Guard::Present;
}

bool WindowsTunnel::release() {
    auto ids = QList<UINT64>();
    if (!_impl->engine || !_impl->filters(ids) || FwpmTransactionBegin0(_impl->engine, 0)) return false;
    auto ok = true;
    for (const auto id : ids) if (FwpmFilterDeleteById0(_impl->engine, id)) { ok = false; break; }
    if (ok) {
        const auto status = FwpmSubLayerDeleteByKey0(_impl->engine, &Sublayer);
        ok = status == ERROR_SUCCESS || status == FWP_E_SUBLAYER_NOT_FOUND;
    }
    if (ok) {
        const auto status = FwpmProviderDeleteByKey0(_impl->engine, &Provider);
        ok = status == ERROR_SUCCESS || status == FWP_E_PROVIDER_NOT_FOUND;
    }
    if (ok) ok = !FwpmTransactionCommit0(_impl->engine);
    if (!ok) FwpmTransactionAbort0(_impl->engine);
    return ok;
}
}
