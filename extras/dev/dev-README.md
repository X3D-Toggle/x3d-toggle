# AMD X3D V-Cache Technology Optimizer — Developer Environment (v2.2.0)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)
[![Architecture: Freestanding C](https://img.shields.io/badge/Architecture-Freestanding%20C-orange.svg)](../../docs/ARCHITECTURE.md)
[![Engine: eBPF](https://img.shields.io/badge/Engine-eBPF-green.svg)](../../README.md)

## Optional Developer Payload (`x3d-toggle-dev`)

The developer environment is **optional** and is **not** installed by a default `make install` (`INSTALL_DEV ?= 0`).

### Installing the Developer Environment
* **Via Make:**
  ```bash
  sudo make install-dev
  # or together with base install:
  sudo make install INSTALL_DEV=1
  ```
* **Via Deploy / Setup:**
  ```bash
  ./deploy.sh --dev      # or ./deploy.sh --full
  # or opt into Developer Mode interactively via:
  sudo make setup
  ```
* **Via Arch Package Split:**
  ```bash
  paru -S x3d-toggle-dev
  ```

### Included Toolsets & Services
* Static & runtime analyzers under `extras/dev/dev-toolsets/` (`clang.sh`, `cppcheck.sh`, `shellcheck.sh`, `valgrind.sh`, `debug.sh`, `codeql/`)
* Service-owned debug observer unit (`x3d-toggle-debug.service`) and dedicated Polkit rule (`packaging/50-x3d-toggle-dev.rules`)
* Bounded latency timer (`x3d-toggle latency-timer 0|1`), switch latency readout (`x3d-toggle switch-latency`), and non-mutating hardware dry-run validation (`x3d-toggle dry-run <target>`)

**Copyright ©️ 2026 Pyrotiger - distributed under the GPLv3 License**

* See [LICENSE](../../LICENSE) for more information.
