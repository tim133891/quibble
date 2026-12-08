/* Experimental RAID0 read path. No on-disk writes. */
static volume* stripe_member(volume* vol, const CHUNK_ITEM_STRIPE* stripe) {
    volume* found = NULL;
    LIST_ENTRY* le;
    for (le = volumes.Flink; le != &volumes; le = le->Flink) {
        volume* v = _CR(le, volume, list_entry);
        if (memcmp(&v->sb->uuid, &vol->sb->uuid, sizeof(BTRFS_UUID)) ||
            v->sb->dev_item.dev_id != stripe->dev_id ||
            memcmp(&v->sb->dev_item.device_uuid, &stripe->dev_uuid, sizeof(BTRFS_UUID)))
            continue;
        if (found || !v->block || !v->block->Media || !v->block->Media->MediaPresent || !v->disk_io ||
            v->media_id != v->block->Media->MediaId ||
            v->sb->generation != vol->sb->generation ||
            v->sb->chunk_tree_addr != vol->sb->chunk_tree_addr ||
            v->sb->root_tree_addr != vol->sb->root_tree_addr)
            return NULL;
        found = v;
    }
    return found;
}

static EFI_STATUS read_stripe(volume* v, uint64_t base, uint64_t relative,
                              uint32_t size, void* data) {
    uint64_t offset, last;
    uint32_t block_size = v->block->Media->BlockSize;
    if (!size || !block_size || relative > (uint64_t)-1 - base)
        return EFI_VOLUME_CORRUPTED;
    offset = base + relative;
    if (offset > (uint64_t)-1 - (size - 1))
        return EFI_VOLUME_CORRUPTED;
    last = offset + size - 1;
    if (last >= v->sb->dev_item.num_bytes || last / block_size > v->block->Media->LastBlock)
        return EFI_VOLUME_CORRUPTED;
    return v->disk_io->ReadDisk(v->disk_io, v->block->Media->MediaId, offset, size, data);
}

static EFI_STATUS read_data(volume* vol, uint64_t address, uint32_t size, void* data) {
    uint8_t* out = data;
    if (size && address > (uint64_t)-1 - (size - 1))
        return EFI_INVALID_PARAMETER;
    while (size) {
        chunk* c = NULL;
        CHUNK_ITEM_STRIPE* stripes;
        LIST_ENTRY* le;
        uint64_t off, available, profile;
        uint32_t take;
        EFI_STATUS status = EFI_VOLUME_CORRUPTED;
        for (le = vol->chunks.Flink; le != &vol->chunks; le = le->Flink) {
            chunk* candidate = _CR(le, chunk, list_entry);
            if (address >= candidate->address && address - candidate->address < candidate->chunk_item.size) {
                c = candidate;
                break;
            }
        }
        if (!c || !c->chunk_item.num_stripes)
            return EFI_VOLUME_CORRUPTED;
        off = address - c->address;
        available = c->chunk_item.size - off;
        take = available < size ? (uint32_t)available : size;
        stripes = (CHUNK_ITEM_STRIPE*)((uint8_t*)&c->chunk_item + sizeof(CHUNK_ITEM));
        profile = c->chunk_item.type & ~(uint64_t)(BLOCK_FLAG_DATA | BLOCK_FLAG_SYSTEM | BLOCK_FLAG_METADATA);
        if (profile == BLOCK_FLAG_RAID0) {
            uint64_t stripe_len = c->chunk_item.stripe_length;
            uint64_t stripe_number, within, row, relative;
            unsigned int index, i, j;
            volume* member = NULL;
            if (c->chunk_item.num_stripes < 2 || !stripe_len ||
                !vol->sb->sector_size || stripe_len % vol->sb->sector_size ||
                c->chunk_item.size % stripe_len ||
                (c->chunk_item.size / stripe_len) % c->chunk_item.num_stripes)
                return EFI_VOLUME_CORRUPTED;
            stripe_number = off / stripe_len;
            within = off % stripe_len;
            index = stripe_number % c->chunk_item.num_stripes;
            row = stripe_number / c->chunk_item.num_stripes;
            if (row > ((uint64_t)-1 - within) / stripe_len)
                return EFI_VOLUME_CORRUPTED;
            relative = row * stripe_len + within;
            if (stripe_len - within < take)
                take = (uint32_t)(stripe_len - within);
            for (i = 0; i < c->chunk_item.num_stripes; i++) {
                volume* v = stripe_member(vol, &stripes[i]);
                if (!v)
                    return EFI_VOLUME_CORRUPTED;
                for (j = 0; j < i; j++) {
                    if (stripes[i].dev_id == stripes[j].dev_id)
                        return EFI_VOLUME_CORRUPTED;
                }
                if (i == index)
                    member = v;
            }
            status = read_stripe(member, stripes[index].offset, relative, take, out);
        } else if (profile == 0 || profile == BLOCK_FLAG_RAID1 || profile == BLOCK_FLAG_DUPLICATE) {
            if (profile == 0 && c->chunk_item.num_stripes != 1)
                return EFI_VOLUME_CORRUPTED;
            for (unsigned int i = 0; i < c->chunk_item.num_stripes; i++) {
                volume* member = stripe_member(vol, &stripes[i]);
                if (!member)
                    continue;
                status = read_stripe(member, stripes[i].offset, off, take, out);
                if (!EFI_ERROR(status))
                    break;
            }
        } else {
            do_print("Unsupported Btrfs chunk profile.\n");
            return EFI_UNSUPPORTED;
        }
        if (EFI_ERROR(status)) {
            do_print_error("read_stripe", status);
            return status;
        }
        size -= take;
        if (size) {
            address += take;
            out += take;
        }
    }
    return EFI_SUCCESS;
}
