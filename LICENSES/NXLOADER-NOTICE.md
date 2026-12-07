# nxloader provenance

The files under `src/loader/nxloader/` are a vendored copy of the generic
NextOS `nxloader` core from the inspected Gunbrick reference:

- repository: `https://github.com/NextOs-Ports/nextos_ports_android`
- source commit: `e231b26df7c0c1005529fa303070685db82d3a5b`
- reference path: `ports/gunbrick/vendor/nxloader`
- version in the copied header: `0.5.0`, API `1.3`

They retain their upstream SPDX notices and are GPL-3.0-or-later. The DFU
adapter around them is separate and does not modify the reference checkout.
