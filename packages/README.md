# ARM64 Debian package

`cutefish-compositor_1.0-1+crystalglass.9_arm64.deb` is built for Debian Trixie
from compositor source revision `214d8fad7e22c1d6ce6bac343e598f330024302c`
(the Crystal Glass/Selkies merge on `main`). It includes Crystal Glass Settings.

The build uses `Dockerfile.webtop`, the pinned Selkies base, `linux/arm64`
and QEMU user-mode emulation on an amd64 host. Build commands and Debian
repository setup are documented in the root README.

Verify the downloaded package from this directory:

```sh
sha256sum --check SHA256SUMS
dpkg-deb -f cutefish-compositor_1.0-1+crystalglass.9_arm64.deb Package Version Architecture
```

Install on an ARM64 Debian Trixie system with the Cutefish repository configured:

```sh
sudo apt install ./cutefish-compositor_1.0-1+crystalglass.9_arm64.deb
```

The same binary is attached to the existing
[v1.0-crystalglass.9 release](https://github.com/djmanri3/cutefish-compositor/releases/tag/v1.0-crystalglass.9),
which also provides the amd64 package.

Validation on linux/arm64 under QEMU: package resources and runtime dependencies,
AArch64 ELF headers, installation with dpkg, apt dependency consistency, dynamic
library resolution and compositor CLI startup. Crystal Glass configuration,
window policy, damage, subsurfaces, EGL pixel checks (Mesa llvmpipe), session
D-Bus persistence/defaults and remote scroll tests pass. Physical ARM hardware
and an interactive ARM desktop session were not tested.
