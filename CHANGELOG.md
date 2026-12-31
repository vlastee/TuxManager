# 1.1.0.gpu5
  * Services: the services of the current user (systemctl --user) are now listed too, and can be started and stopped
  * Services: new User column with the account every service runs as

# 1.1.0.gpu4
  * Processes: new Download and Upload columns show the network traffic of every process, in the table and in the tree (TCP only)
  * Processes: the full command of a process can be opened as text, with a double click on the Command column or from the context menu

# 1.1.0.gpu3
  * The window can be made smaller again: every page of the Performance tab now scrolls when it doesn't fit
  * Processes: searching in the tree view now opens the branches with matches, and restores the tree afterwards
  * Processes: signals and priority changes are no longer sent to processes that ended while the dialog was open, their PID could already belong to a different process
  * Processes and Services: choosing About in the menu of the column headers no longer hides the first column
  * Processes and Services: the last visible column can't be hidden anymore, there was no way to get the columns back
  * Services: a refresh that was due while a context menu was open is no longer skipped
  * Performance: graphs now cover the selected time at every refresh interval, not only at 1 second
  * Performance: the tooltip of a graph now updates while the mouse rests on it
  * Run new task: files selected with Browse can be started
  * Processes, Users and Services: the lists are loaded once when the application starts with refresh paused, instead of staying empty
  * Processes, Users and Services: names are sorted without regard to upper and lower case
  * Users: branches stay open and the selection is kept when the order of users or processes changes
  * Users: sorting works while refresh is paused, and no longer causes wrong CPU values for a moment
  * Users: nobody and the dynamic users of systemd services are no longer listed as logged in users
  * Users: Go to process now also works when the process list was not loaded yet
  * Services: the window no longer freezes while a service is started or stopped, for example while a password is asked
  * Services: a refused or cancelled action is no longer repeated through systemctl, which could ask for the password again
  * Services: names and descriptions with accents or other non-English letters are shown correctly
  * Performance: network interfaces and disks connected while the application runs now get a page, and the page hides when they are gone
  * Performance: newly connected devices no longer start with a huge false peak
  * Performance: the scale of throughput graphs follows the visible time, so an old peak no longer keeps them flat
  * Perf -> Disk: fixed missing formatted size of disks mounted at a path with a space
  * Perf -> Network: address, speed and type are updated while the page is open
  * Perf -> Network: speeds in bits use decimal units, a full 1 Gb/s link is no longer shown as 954 Mb/s
  * Perf -> GPU: engines that a driver reports later are added to the lists
  * Fixed a crash when closing the application while a refresh was stuck

# 1.1.0.gpu2
  * Processes: GPU % and GPU MEM now also work with AMD (amdgpu) and Intel (i915, xe) GPUs, using the DRM usage statistics of the kernel
    * Only processes of the current user can be read, unless Tux Manager runs as root
    * GPU handles that are shared by several processes are counted once
  * Processes: GPUs of different vendors are combined, memory is summed and the load is the one of the busiest GPU
  * Processes: the width of the PID column in the tree view is now remembered

# 1.1.0.gpu1
Release of the [vlastee/TuxManager](https://github.com/vlastee/TuxManager) fork, based on upstream master after 1.1.0.

Changes in this fork:
  * Processes: added GPU % and GPU MEM columns to the table and tree (NVIDIA, through NVML)
    * The column layout is stored separately, so the layout saved by an upstream build is kept
  * Processes and Users: CPU % is now a share of the whole processor (0 - 100 %) instead of a single thread
  * Processes, Users and Services: the first click on a column header sorts highest first

Upstream changes since 1.1.0:
  * Perf -> CPU: process and thread counts are now shown right after launch instead of 0
  * Perf -> Disk: show average response time
  * Perf -> Disk: fixed formatted size and system disk detection on LVM, LUKS and dm-raid volumes
  * Perf -> Memory: slots and speed are now shown without root (requires systemd 245 or newer)
  * AppImages now bundle the Qt Wayland plugin and run natively on Wayland instead of through Xwayland (#93)
  * Dark mode and icon theme are now detected on GNOME, Cinnamon and MATE when Qt is not able to do it on its own (#94)

# 1.1.0
  * Added application icons to the process table and tree, with an option to hide them
  * Process names now appear before PIDs by default, with the tree hierarchy beside names and icons
  * Process task and thread counts now reflect filters, with overall totals shown when items are hidden
  * Added Brazilian Portuguese (pt_BR) localization
  * Added the Delete keyboard shortcut to terminate selected processes in the table and tree
  * Extended truncated process names using matching command-line names while preserving custom process names
  * Fixed AMD SMI GPU temperatures incorrectly showing as 0 degrees Celsius
  * Fixed Qt 5 build compatibility for process identity hashing
  * Fixed Nix builds failing to find the translation compiler (lrelease)
  * Debian/Ubuntu packaging now preserves the existing changelog history
  * AppImages now bundle SVG icon support and avoid stripping failures with modern libraries
  * Updated process screenshots and documented installation from Nixpkgs

# 1.0.8
  * Added localization support based on the system locale for:
    * Simplified Chinese
    * Czech
  * Added shared, text/code and data/stack memory columns to the process table and tree
    * Existing saved column layouts are migrated safely to the new column schema
  * Improved consistency when switching between flat and tree process views
  * Performance side panel context menu now follows the configured group order
  * Added detection for guests running under Apple Virtualization
  * Packaging support for openSUSE distro

# 1.0.7
  * Performance side panel is now resizable
  * Implemented compressed memory support
  * Visual improvements of process tree
  * Refactored run new task

# 1.0.6
  * Memory view now shows compressed memory when zswap is used
  * Implemented Intel GPU backend

# 1.0.5
  * Perf -> Network:
      * Show all IPv6 addrs instead of just the first one
      * Implemented toggle between bytes vs bits for NICs
  * UI: minor visual fixes of services table
  * Implemented ability to reorder performance widgets in side panel
  * Expose more NVML metrics: freq and power usage
  * Support for AMD GPUs via AMDSMI

# 1.0.4
  * Services control (via d-bus / systemctl)
  * Option to display stats for each swap device separately
  * Dynamically load / unload swap devices as they are added / disabled
  * Notify user when they try to send signal to processes owned by different UID
  * Run new task option
  * Open terminal option
  * New icon
  * IO metrics for processes
  * Updated virtual GPU / CD driver blacklist

# 1.0.3
  * Performance improvements (app uses less RAM and CPU now)
  * Fixed various visual glitches (graphs now look better)
  * Fixed disk enumeration logic

# 1.0.2
  * Improved context menu (copy, confirmations)
  * Show if running as root in title
  * Implemented tree view in processes list
  * Persistent table header settings
  * Added 15s interval
  * Moved interval settings to context menus

# 1.0.1

  * New color scheme dialog allowing users to override colors
  * Improved support for light theme
  * Improved services tab (faster refresh and search)
  * Support for DRM GPUs
