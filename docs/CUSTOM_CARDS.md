# Custom Cards

X3D Toggle GUI frontends can load bounded declarative cards from INI files.
Custom cards are data for the shared presenter; they are not shell scripts and
cannot add arbitrary executables, systemd units, kernel write paths, IPC
commands, UIDs, or Polkit actions.

## Locations and precedence

Cards ending in `.conf` are loaded from:

1. `/etc/x3d-toggle.d/cards.d/`
2. `$XDG_CONFIG_HOME/x3d-toggle/cards.d/`, or
   `~/.config/x3d-toggle/cards.d/` when `XDG_CONFIG_HOME` is unset

Each directory is read in lexical filename order. System cards load before user
cards. A user custom card with the same ID replaces a system custom card. A
drop-in can never replace one of the built-in card IDs. Within one origin, the
last card with a duplicate custom ID wins.

Files ending in `.conf.disabled`, symlinks, and names not ending exactly in
`.conf` are ignored. The loader accepts at most 64 filenames per directory,
64 diagnostics, 32 items per card, and 64 user/system drop-ins beyond the
built-in registry.

To enable the shipped example:

```sh
install -Dm600 config/cards.d/example.card.conf.disabled \
  "${XDG_CONFIG_HOME:-$HOME/.config}/x3d-toggle/cards.d/example.card.conf"
```

Restart the GUI after changing a card file. Loader diagnostics retain the first
64 skipped/rejected entries and are surfaced by the frontend.

## File format

A card has exactly one `[card]` section followed by one or more
`[item.<item-id>]` sections. `#` and `;` comment lines are accepted outside a
value. Keys are case-sensitive.

```ini
[card]
id=host-telemetry
title=Host Telemetry
page=dashboard
mode=current
detached=0
clickable=0
cap_mask=none

[item.package-temperature]
label=Package Temperature
type=telemetry
binding=path
read_path=/sys/class/hwmon/hwmon0/temp1_input
unit=C
backend_ready=1
```

IDs are safe tokens containing letters, digits, `.`, `_`, or `-`, up to 47
bytes. Card titles and item labels may contain printable text up to the limits
in `cards.h`.

## `[card]` keys

| Key | Required | Values |
| --- | --- | --- |
| `id` | yes | Unique safe card ID |
| `title` | yes | Display title |
| `page` | yes | `dashboard`, `cpu`, `gpu`, `thread`, `service`, `profile`, `advanced`, `developer`, `extras` |
| `mode` | yes | `current`, `staged`, `immediate`, `danger` |
| `detached` | no | `0/1`, `false/true`, `no/yes`, or `off/on` |
| `clickable` | no | Same boolean forms as `detached` |
| `cap_mask` | no | `none`, `0`, numeric mask, or `|`-separated capability names |

Custom `danger` cards are rejected. The danger mode is reserved for reviewed
built-in actions because it represents an additional confirmation boundary.
The parser vocabulary is exactly
`dashboard|cpu|gpu|thread|service|profile|advanced|developer|extras`.

## `[item.<id>]` keys

| Key | Meaning |
| --- | --- |
| `label` | Required display label |
| `type` | `telemetry`, `toggle`, `slider`, `number`, `dropdown`, `input`, `action`, `topology`, or `log` |
| `binding` | `static`, `model`, `config`, `ipc`, `path`, or `stub` |
| `model_key` | Safe model lookup key for `binding=model` |
| `config_key` | Allowlisted runtime config key for `binding=config` |
| `read_command` | Fixed allowlisted read command for `binding=ipc` |
| `apply_command` | Fixed allowlisted mutation; it may contain one `{value}` token |
| `read_path` | Fixed allowlisted read-only path for `binding=path` |
| `launcher_id` | One fixed launcher catalog ID |
| `button_id` | One fixed button catalog ID |
| `unit` | Display suffix |
| `default` | Default/current text value |
| `on` / `off` | Exact toggle values |
| `min` / `max` / `step` | Integer range/step for sliders and numbers |
| `cap_mask` | Visibility capability requirement |
| `backend_ready` | Boolean; `0` keeps the control disabled |
| `options` | Comma-separated `label:value` pairs, at most 12 |

When `type` and `binding` are omitted they default to `telemetry` and `static`.
The item step defaults to `1`, and `backend_ready` defaults to `1`.

`static`, `model`, `config`, `ipc`, and `path` bindings populate values from
different fixed sources:

- `static`: the declared `default`;
- `model`: the exact bounded shared-model key;
- `config`: an allowlisted config read and validated `SET_CONFIG` write;
- `ipc`: a read-only command from the loader command allowlist;
- `path`: a bounded read from the path allowlist;
- `stub`: an inert preview only; it cannot define a model/config/path/command,
  launcher, button, or `backend_ready=1`.

`apply_command`, `launcher_id`, and `button_id` are mutually exclusive.
The exact binding vocabulary is
`static`, `model`, `config`, `ipc`, `path`, `stub`.

### Capability names

`cap_mask` accepts `none`, `0`, a numeric mask, or a `|`-separated list of:

- `CAP_BORE`
- `CAP_THP`
- `CAP_SPLIT_LOCK`
- `CAP_NMI_WATCHDOG`
- `CAP_FASTOPEN`
- `CAP_QDISC`
- `CAP_AOD`
- `CAP_AOD_SMT`
- `CAP_DYNAMIC_EPP`
- `CAP_FLOOR_FREQ`
- `CAP_PREFCORE_RANK`
- `CAP_TCP_CONG`
- `CAP_PCIE_ASPM`
- `CAP_CPU_DMA_LAT`

Unknown names are rejected.

## Security boundary

The card loader validates every read and mutation before the card is added.

### Read paths

Allowed paths must be absolute and beneath:

- `/proc/`, except dangerous escape components `root`, `cwd`, `exe`, `fd`,
  `map_files`, and `ns`;
- `/sys/class/hwmon/`;
- `/sys/devices/`.

`..`, magic-link traversal, and paths longer than the loader bound are
rejected. Reads use a no-follow, beneath-constrained open operation.

### IPC

Every `read_command` and `apply_command` must parse as a real
`IpcCommandSpec`. The loader then applies a second command allowlist. Read
commands are limited to:

`PING`, `MODE`, `STATUS`, `GET_CONFIG`, `GET_TOPOLOGY`, `POLICY_STATUS`,
`FLOOR_FREQ_STATUS`, `DESKTOP_STATUS`, `PREFCORE_RANKS`, `GAMES_LIST`,
`ADVANCED_GET`, `IRQ_STATUS`, `AOD_LIVE`, `AOD_INFO`, and
`GET_SWITCH_LATENCY`.

Mutation commands must be one of the reviewed Phase 3/8/9 verbs already
present in `card_loader.c`, including `SET_CONFIG`, fixed mode/hardware/network
controls, `ADVANCED_SET`, `SET_ASPM`, `SET_DMA_LATENCY`,
`SET_LATENCY_TIMER`, `DESKTOP_SET`, and `NET_KEEPALIVE`. Exact command
arguments are revalidated by the IPC command table. Polkit authorization is
still performed by the runtime service for every dangerous class; a custom card never
grants authorization.

### Fixed launchers and buttons

Custom cards may reference only catalog IDs already reviewed by the program:

- launcher IDs: `lact`, `corectrl`, and `x3d-debug` only in a dev-enabled
  build;
- button IDs: `reset`, `advanced`, `developer`, `force-unsupported`, `debug`,
  `service-boot`, and `emergency-override`.

No executable path is accepted from a card. Raw commands, arbitrary UIDs,
arbitrary unit names, `/bin/sh -c`, `system()`, `popen()`, `pkexec`, and
user-supplied paths for mutation are rejected by design.

## Working examples

### Read-only hwmon card

```ini
[card]
id=cpu-package-temperature
title=CPU Package Temperature
page=dashboard
mode=current

[item.temperature]
label=Package
type=telemetry
binding=path
read_path=/sys/class/hwmon/hwmon0/temp1_input
unit=mC
```

The exact `hwmonN` and temperature input depend on the host. A missing or
invalid path remains unavailable rather than falling back to a shell probe.

### Staged config-backed toggle

```ini
[card]
id=custom-debug-toggle
title=Debug Logging
page=developer
mode=staged

[item.enabled]
label=Enable debug logging
type=toggle
binding=config
config_key=DEBUG_ENABLE
default=0
on=1
off=0
backend_ready=1
```

The card sends only `SET_CONFIG DEBUG_ENABLE <0|1>` after normal capability,
IPC, and authorization checks.

### Detached fixed quick action

```ini
[card]
id=quick-cache-mode
title=Cache Mode
page=dashboard
mode=current
detached=1

[item.apply]
label=Prioritize cache
type=action
binding=static
apply_command=SET_MODE cache
backend_ready=1
```

`detached=1` makes the card eligible for a pinned frontend view. The custom
card selects no executable, window mode, process, or user session.

## Validation and troubleshooting

Common rejection reasons include:

- missing required `id`, `title`, `page`, or `mode`;
- invalid `type`, `binding`, page, mode, capability, or duplicate item ID;
- custom `danger` mode;
- attempt to replace a built-in ID;
- invalid read path or command;
- missing/default-invalid config values;
- too many files, items, options, bytes, or characters;
- a file not named `.conf`, a symlink, or malformed INI;
- a launcher/button that is not in the fixed catalog.

Run the shared parser tests before shipping a new example:

```sh
make test-phase4
make test-phase10
```

The same card contract is consumed by GTK4 and Qt6. A valid card should appear
on the same page, with the same mode, visibility, capability gating, and dirty
state in normal and `--pin-desktop` views.

## Adding a built-in C card

Built-ins are contributor code, not user drop-ins:

1. add a `card_<name>.c` definition returning a `const cardSPEC *`;
2. declare it in `src/frontend/common/cards/cards.h`;
3. register it in `src/frontend/common/cards/cards.c`;
4. add focused parser/population/apply tests;
5. update `CARD_MAX_BUILTINS` and the architecture docs only after all
   frontends compile with the new registry.

Built-in changes still pass through the same IPC, capability, Polkit, and
uncertain-mutation rules as declarative drop-ins.