#include "veyra/remoteplay/Discovery.h"
#include <chiaki/discoveryservice.h>
#include <iphlpapi.h>
#include <ws2tcpip.h>
#include <format>
#include <algorithm>
#include <charconv>
#include <condition_variable>
#include <cstring>
#include <mutex>
namespace veyra::remoteplay {
namespace {
struct DiscoveryResult {
    std::mutex mutex;DiscoveryReport report;
    static void logging(ChiakiLogLevel level,const char* message,void* user) noexcept {
        try {auto& out=*static_cast<DiscoveryResult*>(user);std::lock_guard lock(out.mutex);
            if(level==CHIAKI_LOG_ERROR)out.report.error=-1402;
            if(out.report.diagnostics.size()<256)out.report.diagnostics.emplace_back(message?message:"");
        }catch(...){}
    }
    static void receive(ChiakiDiscoveryHost* hosts,size_t count,void* user) noexcept {
        auto& out=*static_cast<DiscoveryResult*>(user);
        try{std::lock_guard lock(out.mutex);out.report.hosts.clear();
            for(size_t i=0;i<std::min(count,size_t(16));++i)
                if(chiaki_discovery_host_is_ps5(&hosts[i])&&hosts[i].host_addr&&validHost(hosts[i].host_addr))
                    out.report.hosts.push_back({hosts[i].host_addr,hosts[i].state==CHIAKI_DISCOVERY_HOST_STATE_STANDBY,hosts[i].host_id?hosts[i].host_id:""});
        }catch(...){/* Keep callback exceptions out of C. */}
    }
};
void quiet(ChiakiLogLevel,const char*,void*){}

struct ConsoleProbe {
    const char* address;
    const std::string& consoleId;
    std::mutex mutex;
    std::condition_variable_any changed;
    ChiakiDiscoveryHostState state = CHIAKI_DISCOVERY_HOST_STATE_UNKNOWN;

    static void receive(ChiakiDiscoveryHost* hosts, size_t count, void* user) noexcept {
        auto& probe = *static_cast<ConsoleProbe*>(user);
        for (size_t i = 0; i < count; ++i) {
            auto& host = hosts[i];
            if (!chiaki_discovery_host_is_ps5(&host) || !host.host_addr ||
                std::strcmp(host.host_addr, probe.address) != 0)
                continue;
            if (!probe.consoleId.empty() && (!host.host_id || _stricmp(host.host_id, probe.consoleId.c_str()) != 0))
                continue;
            if (host.state == CHIAKI_DISCOVERY_HOST_STATE_UNKNOWN) continue;
            {
                std::lock_guard lock(probe.mutex);
                if (probe.state != CHIAKI_DISCOVERY_HOST_STATE_READY) probe.state = host.state;
            }
            probe.changed.notify_all();
            break;
        }
    }
};

BackendResult sendPs5Wake(const NativeConnectRequest& request, const char* host,
                          ChiakiLog& log, ChiakiDiscovery* discovery) {
    const auto& key = request.credentials.registrationKey;
    const auto end = std::find(key.data(), key.data() + key.size(), '\0');
    uint64_t credential = 0;
    const auto parsed = std::from_chars(key.data(), end, credential, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
        return {false, -1301, "invalid_wakeup_credential"};
    const auto code = chiaki_discovery_wakeup(&log, discovery, host, credential, true);
    return {code == CHIAKI_ERR_SUCCESS, int(code), "chiaki_discovery_wakeup"};
}
}
DiscoveryReport discoverLocalPs5(std::stop_token stop){
    if(stop.stop_requested())return {};
    auto initialized=initializeChiaki();
    if(!initialized.ok)return {{},{"chiaki_lib_init failed"},initialized.code};
    DiscoveryResult result;ChiakiLog log{};
    chiaki_log_init(&log,CHIAKI_LOG_ERROR|CHIAKI_LOG_WARNING|CHIAKI_LOG_INFO,DiscoveryResult::logging,&result);
    std::vector<sockaddr_storage> broadcasts;
    ULONG bytes=16384;std::vector<unsigned char> buffer;
    ULONG code=ERROR_BUFFER_OVERFLOW;
    for(int attempt=0;attempt<3&&code==ERROR_BUFFER_OVERFLOW;++attempt){
        if(bytes>4*1024*1024)break;
        buffer.resize(bytes);
        code=GetAdaptersAddresses(AF_INET,GAA_FLAG_SKIP_ANYCAST|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_DNS_SERVER,
            nullptr,reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()),&bytes);
    }
    if(code!=NO_ERROR)return {{},{std::format("GetAdaptersAddresses failed code={}",code)},int(code)};
    for(auto* adapter=reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());adapter;adapter=adapter->Next){
        if(adapter->OperStatus!=IfOperStatusUp||adapter->IfType==IF_TYPE_SOFTWARE_LOOPBACK||adapter->IfType==IF_TYPE_TUNNEL)continue;
        for(auto* entry=adapter->FirstUnicastAddress;entry;entry=entry->Next){
            if(!entry->Address.lpSockaddr||entry->Address.lpSockaddr->sa_family!=AF_INET||entry->OnLinkPrefixLength==0||entry->OnLinkPrefixLength>30)continue;
            const auto address=ntohl(reinterpret_cast<sockaddr_in*>(entry->Address.lpSockaddr)->sin_addr.s_addr);
            if((address>>24)==127||(address>>16)==0xa9fe||address==0)continue;
            const auto mask=0xffffffffu<<(32-entry->OnLinkPrefixLength);
            sockaddr_storage target{};auto* ipv4=reinterpret_cast<sockaddr_in*>(&target);
            ipv4->sin_family=AF_INET;ipv4->sin_addr.s_addr=htonl(address|~mask);
            if(std::any_of(broadcasts.begin(),broadcasts.end(),[&](const auto& old){return reinterpret_cast<const sockaddr_in*>(&old)->sin_addr.s_addr==ipv4->sin_addr.s_addr;}))continue;
            char printable[INET_ADDRSTRLEN]{};inet_ntop(AF_INET,&ipv4->sin_addr,printable,sizeof(printable));
            result.report.diagnostics.push_back(std::format("interface={} directed_broadcast={}",adapter->IfIndex,printable));
            broadcasts.push_back(target);
        }
    }
    if(broadcasts.empty())return {{},{"No active IPv4 LAN broadcast targets"},-1401};
    sockaddr_storage address{};auto* ipv4=reinterpret_cast<sockaddr_in*>(&address);
    ipv4->sin_family=AF_INET;ipv4->sin_addr.s_addr=INADDR_BROADCAST;ipv4->sin_port=htons(CHIAKI_DISCOVERY_PORT_PS5);
    ChiakiDiscoveryServiceOptions options{};options.hosts_max=16;options.host_drop_pings=20;options.ping_ms=500;options.ping_initial_ms=0;
    options.send_addr=&address;options.send_addr_size=sizeof(sockaddr_in);options.cb=DiscoveryResult::receive;options.cb_user=&result;
    options.broadcast_addrs=broadcasts.data();options.broadcast_num=broadcasts.size();
    ChiakiDiscoveryService service{};
    const auto started=chiaki_discovery_service_init(&service,&options,&log);
    if(started!=CHIAKI_ERR_SUCCESS){result.report.error=int(started);result.report.diagnostics.push_back(std::format("discovery_init failed code={}",int(started)));return std::move(result.report);}
    std::mutex mutex;std::condition_variable_any wait;std::unique_lock lock(mutex);
    wait.wait_for(lock,stop,std::chrono::seconds(6),[]{return false;});
    chiaki_discovery_service_fini(&service);
    result.report.diagnostics.push_back(std::format("discovery finished hosts={} cancelled={}",result.report.hosts.size(),stop.stop_requested()));
    return std::move(result.report);
}
BackendResult wakeLocalPs5(const NativeConnectRequest& request){
    if(!validHost(request.host))return {false,-1300,"invalid_wakeup_host"};
    auto init=initializeChiaki();if(!init.ok)return init;
    ChiakiLog log{};chiaki_log_init(&log,0,quiet,nullptr);
    return sendPs5Wake(request, request.host.c_str(), log, nullptr);
}

LocalPs5Preparation prepareLocalPs5(const NativeConnectRequest& request, std::stop_token stop,
                                   const std::function<void()>& onWaking) {
    using namespace std::chrono_literals;
    using Result = LocalPs5Preparation;
    if (stop.stop_requested()) return Result::Canceled;
    if (!validHost(request.host) || !initializeChiaki().ok) return Result::Undiscovered;

    sockaddr_storage destination{};
    auto& target = *reinterpret_cast<sockaddr_in*>(&destination);
    target.sin_family = AF_INET;
    if (inet_pton(AF_INET, request.host.c_str(), &target.sin_addr) != 1) {
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        addrinfo* addresses = nullptr;
        const int error = getaddrinfo(request.host.c_str(), nullptr, &hints, &addresses);
        if (error || !addresses) return Result::Undiscovered;
        target.sin_addr = reinterpret_cast<const sockaddr_in*>(addresses->ai_addr)->sin_addr;
        freeaddrinfo(addresses);
    }
    if (stop.stop_requested()) return Result::Canceled;
    char address[INET_ADDRSTRLEN]{};
    if (!inet_ntop(AF_INET, &target.sin_addr, address, sizeof(address))) return Result::Undiscovered;

    ConsoleProbe probe{address, request.consoleId};
    ChiakiLog log{};
    chiaki_log_init(&log, 0, quiet, nullptr);
    ChiakiDiscoveryServiceOptions options{};
    options.hosts_max = 16;
    options.host_drop_pings = 60;
    options.ping_ms = 500;
    options.send_addr = &destination;
    options.send_addr_size = sizeof(target);
    options.cb = ConsoleProbe::receive;
    options.cb_user = &probe;
    ChiakiDiscoveryService service{};
    if (chiaki_discovery_service_init(&service, &options, &log) != CHIAKI_ERR_SUCCESS)
        return Result::Undiscovered;
    const std::unique_ptr<ChiakiDiscoveryService, decltype(&chiaki_discovery_service_fini)>
        running(&service, chiaki_discovery_service_fini);

    std::unique_lock lock(probe.mutex);
    probe.changed.wait_for(lock, stop, 1200ms, [&] { return probe.state != CHIAKI_DISCOVERY_HOST_STATE_UNKNOWN; });
    if (stop.stop_requested()) return Result::Canceled;
    if (probe.state == CHIAKI_DISCOVERY_HOST_STATE_READY) return Result::Ready;
    if (probe.state != CHIAKI_DISCOVERY_HOST_STATE_STANDBY) return Result::Undiscovered;
    lock.unlock();
    onWaking();
    if (stop.stop_requested()) return Result::Canceled;
    if (!sendPs5Wake(request, address, log, &service.discovery).ok) return Result::WakeFailed;

    lock.lock();
    const bool ready = probe.changed.wait_for(lock, stop, 25s,
        [&] { return probe.state == CHIAKI_DISCOVERY_HOST_STATE_READY; });
    if (stop.stop_requested()) return Result::Canceled;
    return ready ? Result::Ready : Result::WakeTimedOut;
}
}
