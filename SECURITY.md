# Security and privacy

Use this alpha with non-sensitive tasks, a trusted setup device and an isolated test network. Keep the board physically secure. Anyone with access to the display can read the setup key, and USB service has no login.

Each setup session uses a fresh 12-character WPA2 key. Forget the previous network on your phone if necessary. Stop if the hotspot is open or a previous key still works. Setup uses HTTP without TLS. The session key protects the radio link, not the browser endpoint against impersonation. Do not share the key or use untrusted clients. Close setup explicitly when finished. It also times out after ten idle minutes. E-paper can retain the last image after loss of power.

Task data and saved network credentials are not protected against physical flash extraction. Use a dedicated test SSID. An application update preserves stored data and is not a secure wipe. Network time requires outbound communication. Offline operation needs a valid clock.

For a suspected vulnerability, use **Report a vulnerability** on GitHub if available. Otherwise request a private reporting channel via the [TikDo website](https://mytikdo.com/) before sharing details. Never submit passwords, keys, private tasks, memory dumps or unredacted photos and logs in an issue.
