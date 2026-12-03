#include "veyra/ngx/FgCompatibilitySession.h"
#include "veyra/ngx/AdaMfgUnlock.h"
#include "veyra/ngx/AmpereMfgUnlock.h"
#include "veyra/ngx/NvapiArchSpoof.h"
#include "veyra/ngx/DlssgTransfusion.h"

// Only the documented NGX driver interface is available on this architecture.
namespace veyra::ngx {
struct FgCompatibilitySession::Impl {};
FgCompatibilitySession::FgCompatibilitySession()=default;
FgCompatibilitySession::~FgCompatibilitySession()=default;
bool FgCompatibilitySession::requested(uint32_t,uint32_t){return false;}
bool FgCompatibilitySession::processHealthy(){return true;}
bool FgCompatibilitySession::open(ID3D12Device*,uint32_t,uint32_t,const std::wstring&){return false;}
HMODULE FgCompatibilitySession::provider() const{return nullptr;}
bool FgCompatibilitySession::transfusionProfile() const{return false;}
bool FgCompatibilitySession::prepareDriver(const std::wstring&,const char*,const char*){return false;}
bool FgCompatibilitySession::bindResources(std::span<ID3D12Resource* const>,std::span<ID3D12Resource* const>){return false;}
bool FgCompatibilitySession::beginInitialization(){return false;}
bool FgCompatibilitySession::endInitialization(bool){return false;}
bool FgCompatibilitySession::beginCapabilities(){return false;}
bool FgCompatibilitySession::endCapabilities(){return false;}
bool FgCompatibilitySession::publishStartup(NVSDK_NGX_Parameter*){return false;}
bool FgCompatibilitySession::beginCreate(ID3D12GraphicsCommandList*){return false;}
bool FgCompatibilitySession::endCreate(bool){return false;}
// These optional extensions have no implementation for the ARM64 runtimes.
bool AdaMfgUnlock::adapterIsAda(uint32_t,uint32_t){return false;}
bool AdaMfgUnlock::applied(){return false;}
AdaMfgUnlock::Scan AdaMfgUnlock::scan(HMODULE){return {};}
AdaMfgUnlock::State AdaMfgUnlock::apply(HMODULE,bool){return {};}
bool AmpereMfgUnlock::adapterIsAmpere(uint32_t,uint32_t){return false;}
bool AmpereMfgUnlock::applied(){return false;}
AmpereMfgUnlock::Scan AmpereMfgUnlock::scan(HMODULE){return {};}
AmpereMfgUnlock::State AmpereMfgUnlock::apply(HMODULE,bool,uint64_t){return {};}
bool DlssgTransfusion::applied(){return false;}
DlssgTransfusion::State DlssgTransfusion::snapshot(){return {};}
bool NvapiArchSpoof::install(HMODULE,uint32_t){return false;}
bool NvapiArchSpoof::release(){return true;}
NvapiArchSpoof::State NvapiArchSpoof::snapshot(){return {};}
}
