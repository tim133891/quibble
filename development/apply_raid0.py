#!/usr/bin/env python3
"""Apply the experimental read-path overlay to the exact pinned submodule."""
from pathlib import Path
import subprocess
root = Path(__file__).resolve().parent.parent
sub = root / "btrfs"
expected = "75d1593da5efd4beb89d56d19ccb2382720d7306"
if subprocess.check_output(["git", "-C", str(sub), "rev-parse", "HEAD"], text=True).strip() != expected:
    raise SystemExit("Wrong btrfs-efi revision")
path = sub / "src/btrfs.c"
if subprocess.check_output(["git", "-C", str(sub), "status", "--porcelain", "--", "src/btrfs.c"], text=True).strip():
    raise SystemExit("btrfs.c already modified; refusing to overwrite")
source = path.read_text()
start = source.index("static EFI_STATUS read_data(volume* vol,")
end = source.index("static int keycmp(", start)
if "FIXME - support RAID0." not in source[start:end]:
    raise SystemExit("Unexpected original read path")
source = source[:start] + (root / "development/raid0_read.inc").read_text() + "\n" + source[end:]
def replace_once(old, new):
    global source
    if source.count(old) != 1:
        raise SystemExit("Unexpected Btrfs source anchor: " + old[:80])
    source = source.replace(old, new, 1)

replace_once("    bool chunks_loaded;", "    uint32_t media_id;\n    bool chunks_loaded;")
replace_once("    vol->disk_io = disk_io;", "    vol->disk_io = disk_io;\n    vol->media_id = block->Media->MediaId;")
# Validate the primary superblock rather than accepting unverified metadata.
replace_once("    // FIXME - test CRC32", """    if (sb->csum_type != 0 || sb->sb_phys_addr != superblock_addrs[0] ||
        sb->n > sizeof(sb->sys_chunk_array) || !sb->sector_size ||
        (sb->sector_size & (sb->sector_size - 1)) ||
        sb->node_size < sb->sector_size || sb->node_size > 65536 ||
        (sb->node_size & (sb->node_size - 1)) || !sb->num_devices ||
        sb->num_devices > 256 ||
        sb->log_tree_addr != 0) {
        bs->FreePool(sb);
        bs->CloseProtocol(ControllerHandle, &block_guid, This->DriverBindingHandle, ControllerHandle);
        bs->CloseProtocol(ControllerHandle, &disk_guid, This->DriverBindingHandle, ControllerHandle);
        return EFI_UNSUPPORTED;
    }
    uint32_t stored_crc;
    memcpy(&stored_crc, sb->checksum, sizeof(stored_crc));
    if (stored_crc != ~calc_crc32c(0xffffffff, (uint8_t*)sb + 32, sizeof(superblock) - 32)) {
        bs->FreePool(sb);
        bs->CloseProtocol(ControllerHandle, &block_guid, This->DriverBindingHandle, ControllerHandle);
        bs->CloseProtocol(ControllerHandle, &disk_guid, This->DriverBindingHandle, ControllerHandle);
        return EFI_VOLUME_CORRUPTED;
    }""")
replace_once("    // FIXME - free anything that needs freeing", """    EFI_GUID fs_guid = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
    EFI_GUID quibble_guid = EFI_QUIBBLE_PROTOCOL_GUID;
    EFI_GUID open_subvol_guid = EFI_OPEN_SUBVOL_GUID;
    LIST_ENTRY* le;
    for (le = volumes.Flink; le != &volumes; le = le->Flink) {
        volume* v = _CR(le, volume, list_entry);
        if (v->controller != ControllerHandle)
            continue;
        // Cached roots and outstanding file handles cannot yet be safely reclaimed.
        if (v->chunks_loaded || v->chunks.Flink)
            return EFI_ACCESS_DENIED;
        EFI_STATUS status = bs->UninstallMultipleProtocolInterfaces(ControllerHandle,
            &fs_guid, &v->proto, &quibble_guid, &v->quibble_proto,
            &open_subvol_guid, &v->open_subvol_proto, NULL);
        if (EFI_ERROR(status))
            return status;
        RemoveEntryList(&v->list_entry);
        bs->FreePool(v->sb);
        bs->FreePool(v);
        break;
    }""")
path.write_text(source)

