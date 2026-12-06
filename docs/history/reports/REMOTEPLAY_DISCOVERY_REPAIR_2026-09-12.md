# 2026-09-12 PS5 console discovery and repair

Users are required to practice automatic discovery first, and are not required to log into PSN or change proxy, firewall or account settings.

The old implementation only used 255.255.255.255, waited 3 seconds and turned off the Chiaki log. Currently, active IPv4 interfaces are enumerated through GetAdaptersAddresses, broadcast addresses are calculated and redirected by prefix, loopback/tunnel/link-local and non-broadcast prefixes are filtered; broadcast_addrs are provided to Chiaki. The global broadcast is still retained, searched for 6 seconds and can be cancelled. Added DiscoveryReport to distinguish between initialization/enumeration/sending errors and zero responses; the log has an upper limit and does not record account numbers and pairing keys. Discovery does not rely on Account ID; pairing requirements remain unchanged.

Modification: Discovery.h/.cpp, VeyraRemotePlay.cmake (system iphlpapi library), RemotePlayPanel.cpp, ProductBoundaryTests.cpp. The test passes --discover explicitly calls the product discovery implementation; the default boundary regression does not automatically detect the network.

verify:
- cmd /c out/remoteplay/audit-20260911/build-product.cmd: The first product link reported LNK1104 (logs/remoteplay-discovery-build.log) because the running veyra.exe was occupied; the old window was rebuilt successfully after closing the old window normally (logs/remoteplay-discovery-build-retry.log).
- scripts/run-short-test.ps1, 30 seconds upper limit, boundary executable --discover: 6 seconds search, actual enumeration 198.18.0.3 and 192.168.6.255; received real PS5 response 192.168.6.232, standby=0, hosts=1 error=0. logs/remoteplay-discovery-live.stdout.log. Discover only, not connect/pair/control hosts.
- The same boundary executable returns to exit0 by default, covering no search after cancellation, mailbox, invalid reopen, SDL; logs/remoteplay-discovery-boundary.stdout.log.
- scripts/remoteplay/test-ui.ps1 -PlayerExe./out/remoteplay/product-repair/veyra.exe -OutputDirectory./logs/remoteplay-discovery-ui: PASS, panel switch/invalid pairing local rejection, no actual PS5 pairing.

The current results prove that the repaired version can discover the PS5 on this computer with multiple network cards. It does not prove any firewall/routing environment, nor does it regard the successful discovery as the stream has passed. Full GPU regression was not repeated without modifying the audio/GPU link or runtime. In the next step, the user obtains the Account ID and then pairs. Local Git only, no push or release.
