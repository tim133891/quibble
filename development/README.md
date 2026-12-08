# Windows 11 / RAID0 experimental branch

This branch is NOT a bootable Windows 11 release. The RAID0 read overlay is based on the development-01 algorithm. It only changes the EFI read path; Windows 11 kernel handoff and Windows runtime validation are outstanding. Native Btrfs RAID0, not Linux mdadm or Windows Storage Spaces, is the initial design.

Build: clone recursively, run python3 development/apply_raid0.py, then configure and build using mingw-amd64.cmake. Never use this on irreplaceable data.

Next gates: actual EFI build; test disposable Btrfs member images, superblock checksums, duplicate/stale member lifetime; exact Windows 11 loader ABI on NTFS; WinBtrfs multi-device handoff; cold boots, updates, recovery, crash and integrity testing. RAID0 has no redundancy.

## Windows 11 ABI candidate

Experimental x64 build 26100/26200 selection, base block 0x170, extension 0x1120/0x1130, list initialization and pointer remapping added. Compile-time offset checks included. Unknown newer NT builds are rejected rather than using a Windows 10 ABI. Memory descriptor tree, code integrity/TPM/Secure Boot integration, loader security-version compatibility and optional extension fields remain unvalidated; this is not a stable release. Source layout references: https://www.vergiliusproject.com/kernels/x64/windows-11/25h2/_LOADER_PARAMETER_BLOCK and https://www.vergiliusproject.com/kernels/x64/windows-11/25h2/_LOADER_PARAMETER_EXTENSION .

## Batch 2
- 24H2/25H2 48-byte memory descriptor ABI, virtual-address RB-tree handoff (experimental; kernel tree selection not boot verified), allocation bounds and descriptor reserve.
- Btrfs primary superblock CRC32C and geometry checks, reject dirty log trees, track media IDs, uninstall unused volumes on driver stop; mounted volume teardown intentionally refused pending reference counting.
- Only CRC32C filesystems with clean shutdown are supported by this experimental overlay. No mirror superblock recovery, tree/data checksum verification or RAID runtime handoff verification yet.
- Descriptor ABI references: https://www.vergiliusproject.com/kernels/x64/windows-11/25h2/_MEMORY_ALLOCATION_DESCRIPTOR .

## Physical test preparation
The archive contains Debug/ and RelWithDebInfo/ EFI binaries and a freeldr.ini.example. Do not erase Linux solely because a build passes. Prepare a Windows 11 installer and independent Linux recovery media. Keep full external backups. First install Windows normally to NTFS and install the signed WinBtrfs driver, disable hibernation and shut down cleanly; offline migration preserving NTFS metadata is still required. The EFI test media uses EFI/BOOT/BOOTX64.EFI copied from Debug/quibble.efi, EFI/BOOT/drivers/ containing the two matching EFI drivers, and EFI/BOOT/freeldr.ini with the actual Btrfs filesystem UUID in the example. Do not install the example with the placeholder still present. This is an experimental boot path, not a supported Windows Setup target. Do not overwrite the existing ESP or production array during development.

The production RB-tree constructor is extracted and compiled by the host CI test, checking 4096 shapes and virtual links. The x64 kernel entry now loads all operands before changing RSP and provides aligned shadow space; it cannot return to the old stack. These changes do not establish kernel boot success.
