# Tux Manager (fork with per-process GPU and network usage)

A Linux Task Manager alternative built with Qt6, inspired by the Windows Task Manager but designed to go further - providing deep visibility into system processes, performance metrics, users, and services.

This is a fork of [benapetr/TuxManager](https://github.com/benapetr/TuxManager) by Petr Bena, who wrote the application. It adds a few things on top of the original:

| Change | Details |
| --- | --- |
| **GPU % and GPU MEM columns** | See which process uses the graphics card (NVIDIA, AMD or Intel), in both the process table and the process tree. Click a column to sort by it. |
| **Download and Upload columns** | See which process uses the network, in both views. |
| **Full command** | Double-click the Command column, or right-click a process and choose *Show full command...*, to read and copy the whole command. |
| **Your own services** | The Services tab also lists the services of your user (`systemctl --user`), and a User column shows the account every service runs as. |
| **CPU % of the whole processor** | All threads together are 100 %, like in Windows Task Manager. On a 24-thread CPU, a process that keeps one thread busy shows about 4 %, where the original shows 100 %. |
| **Highest first** | The first click on a column header sorts descending, the second click reverses it. |

![Processes with GPU and network columns](screenshots/process.png)

![Full command of a process](screenshots/command.png)

### Notes on the GPU columns

| GPU | Source | Processes you can see |
| --- | --- | --- |
| NVIDIA | Proprietary driver (`libnvidia-ml.so.1`) | All users |
| AMD | Kernel driver `amdgpu` | Your own, all users when run as root |
| Intel | Kernel driver `i915` or `xe` | Your own, all users when run as root |

* An empty cell means that the process does not use a GPU, or that the kernel does not let you read it. On AMD and Intel this can include parts of the desktop itself.
* With more than one GPU, also from different vendors, GPU MEM is the sum of all of them and GPU % is the busiest one.
* On AMD and Intel, GPU % is the busiest engine (for example 3D or video encoding), and GPU MEM includes system memory used for graphics. Older kernels may not report the memory for Intel.
* AMD was tested on integrated graphics (Ryzen 9 9900X) next to an NVIDIA card. Intel and setups with several cards were only tested with simulated driver data, not on real hardware.
* Values refresh together with the rest of the table. The NVIDIA driver samples the load about once per second, so very short spikes may not show up.
* To hide or show columns, right-click any column header.

### Notes on the network columns

* Only TCP connections are counted, because Linux has no per-connection counters for UDP. Traffic over QUIC / HTTP3 (some video sites in browsers), most games and voice calls is missing.
* You see your own processes, and those of all users when run as root. An empty cell means that no TCP connection to another computer was found.
* Connections within your own computer are not counted. Those to other devices on your local network are.
* Very short connections that open and close between two refreshes can be missed.

[Open full-size screenshots](screenshots/screenshots.md)

## Screenshots (Dark Theme)

| Process tree | CPU |
| --- | --- |
| <img src="screenshots/process_tree.png" alt="Process tree view" width="420"> | <img src="screenshots/cpu.png" alt="CPU view" width="420"> |
| Memory | GPU |
| <img src="screenshots/readme.png" alt="Memory view" width="420"> | <img src="screenshots/gpu.png" alt="GPU view" width="420"> |

## Screenshots (Light Theme)

| CPU | Memory |
| --- | --- |
| <img src="screenshots/ubuntu/cpu.png" alt="CPU view" width="420"> | <img src="screenshots/ubuntu/mem.png" alt="Memory view" width="420"> |
| Disk | Swap |
| <img src="screenshots/ubuntu/disk.png" alt="Disk view" width="420"> | <img src="screenshots/ubuntu/swap.png" alt="Swap view" width="420"> |
| Processes | Process tree |
| <img src="screenshots/ubuntu/process.png" alt="Processes view" width="420"> | <img src="screenshots/ubuntu/process_tree.png" alt="Process tree view" width="420"> |
| Users | Services |
| <img src="screenshots/ubuntu/user.png" alt="Users view" width="420"> | <img src="screenshots/ubuntu/systemctl.png" alt="Services view" width="420"> |

## Installing

### Ubuntu 26.04
Download the `.deb` file from the [releases of this fork](https://github.com/vlastee/TuxManager/releases), then install it from the folder you saved it in:
```bash
sudo apt install ./tux-manager_*_amd64.deb
```
It replaces the original `tux-manager` package if that is installed.

### Nix flake
Add the following to your `flake.nix`:
```nix
inputs.tuxManager.url = "github:vlastee/TuxManager/";
inputs.tuxManager.inputs.nixpkgs.follows = "nixpkgs"; # optional, deduplicates dependencies
```
You can then access the package at: `inputs.tuxManager.packages.${pkgs.stdenv.hostPlatform.system}.default`

### Others
[Build it](#building) yourself. The scripts in [packaging](packaging/README.md) can create packages for Debian, Fedora, Arch, AppImage and Flatpak.

The packages in the Arch and Nixpkgs repositories, and the [upstream releases](https://github.com/benapetr/TuxManager/releases), are the original version without the changes listed above.

## Building

### qmake

```bash
# cd to root of the repo and then:
mkdir build && cd build
qmake6 ../src
make -j$(nproc)
./tux-manager
```

## Translating

To test a different UI locale without changing the system settings, override
the process locale when launching the application:

```bash
LC_ALL=zh_CN.UTF-8 ./tux-manager  # Simplified Chinese
LC_ALL=cs_CZ.UTF-8 ./tux-manager  # Czech
LC_ALL=pt_BR.UTF-8 ./tux-manager  # Brazilian Portuguese
LC_ALL=C ./tux-manager            # Built-in English
```

The requested locale may need to be generated or installed on the host system.

**Important note regarding AI-assisted translations:** Please do NOT submit translations generated "blindly" by AI without review by a native speaker of the language.

## Core philosophy and goals of this project

* KISS - keep it simple stupid
* Lean and clean codebase, minimal system footprint (low RAM and CPU usage)
* Stability and reliability, easy debugging
* No overengineered or unnecessary extra features
* Simple packaging flow - for each packaging tool, there should be a script or 1 line command
* Minimal dependencies on 3rd party libs besides Qt so that building anywhere should be trivial
* Keep everything well documented

## License

GPL-3.0-or-later. Tux Manager is Copyright (C) 2026 Petr Bena; the changes in this fork are released under the same license.
