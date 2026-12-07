# Windows 11 / RAID0 experimental branch

This branch is NOT a bootable Windows 11 release. The RAID0 read overlay is based on the development-01 algorithm. It only changes the EFI read path; Windows 11 kernel handoff and Windows runtime validation are outstanding. Native Btrfs RAID0, not Linux mdadm or Windows Storage Spaces, is the initial design.

Build: clone recursively, run python3 development/apply_raid0.py, then configure and build using mingw-amd64.cmake. Never use this on irreplaceable data.

Next gates: actual EFI build; test disposable Btrfs member images, superblock checksums, duplicate/stale member lifetime; exact Windows 11 loader ABI on NTFS; WinBtrfs multi-device handoff; cold boots, updates, recovery, crash and integrity testing. RAID0 has no redundancy.
