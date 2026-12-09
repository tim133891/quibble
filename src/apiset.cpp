/* Copyright (c) Mark Harmstone 2020
 *
 * This file is part of Quibble.
 *
 * Quibble is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public Licence as published by
 * the Free Software Foundation, either version 3 of the Licence, or
 * (at your option) any later version.
 *
 * Quibble is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public Licence for more details.
 *
 * You should have received a copy of the GNU Lesser General Public Licence
 * along with Quibble.  If not, see <http://www.gnu.org/licenses/>. */

#include <string.h>
#include "quibble.h"
#include "misc.h"
#include "peload.h"
#include "x86.h"
#include "print.h"

void* apiset;
unsigned int apisetsize;
void* apisetva;

EFI_STATUS load_api_set(EFI_BOOT_SERVICES* bs, LIST_ENTRY* images, EFI_PE_LOADER_PROTOCOL* pe, EFI_FILE_HANDLE dir,
                        void** va, uint16_t version, LIST_ENTRY* mappings, command_line* cmdline) {
    EFI_STATUS Status;
    IMAGE_SECTION_HEADER* sections;
    UINTN num_sections;
    EFI_PE_IMAGE* dll;

    if (version == _WIN32_WINNT_WIN8) {
        image* img;
        uint32_t size;

        Status = add_image(bs, images, L"ApiSetSchema.dll", LoaderSystemCode, L"system32", false, NULL, 0, false);
        if (EFI_ERROR(Status)) {
            print_error("add_image", Status);
            return Status;
        }

        img = _CR(images->Blink, image, list_entry); // get last item

        Status = load_image(img, L"ApiSetSchema.dll", pe, *va, dir, cmdline, 0);
        if (EFI_ERROR(Status)) {
            print_error("load_image", Status);
            return Status;
        }

        dll = img->img;

        size = dll->GetSize(dll);

        if ((size % EFI_PAGE_SIZE) != 0)
            size = ((size / EFI_PAGE_SIZE) + 1) * EFI_PAGE_SIZE;

        *va = (uint8_t*)*va + size;
    } else { // only passed to NT as an image on Windows 8
        EFI_FILE_HANDLE file;

        Status = open_file(dir, &file, L"ApiSetSchema.dll");
        if (EFI_ERROR(Status)) {
            print_string("Loading of ApiSetSchema.dll failed.\n");
            print_error("file open", Status);
            return Status;
        }

        Status = pe->Load(file, NULL, &dll);
        if (EFI_ERROR(Status)) {
            print_error("PE load", Status);
            file->Close(file);
            return Status;
        }

        file->Close(file);
    }

    Status = dll->GetSections(dll, &sections, &num_sections);
    if (EFI_ERROR(Status)) {
        print_error("GetSections", Status);
        return Status;
    }

    apiset = NULL;

    for (unsigned int i = 0; i < num_sections; i++) {
        if (!strcmp(sections[i].Name, ".apiset")) {
            if (sections[i].VirtualSize == 0) {
                print_string(".apiset section size was 0.\n");
                return EFI_INVALID_PARAMETER;
            }

            apiset = (uint8_t*)dll->Data + sections[i].VirtualAddress;
            apisetsize = sections[i].VirtualSize;

            break;
        }
    }

    if (!apiset) {
        print_string("Could not find .apiset section in ApiSetSchema.dll.\n");
        return EFI_NOT_FOUND;
    }

    if (version >= _WIN32_WINNT_WINBLUE) {
        EFI_PHYSICAL_ADDRESS addr;
        void* newapiset;

        Status = bs->AllocatePages(AllocateAnyPages, EfiLoaderData, page_count(apisetsize), &addr);
        if (EFI_ERROR(Status)) {
            print_error("AllocatePages", Status);
            return Status;
        }

        newapiset = (void*)(uintptr_t)addr;

        memcpy(newapiset, apiset, apisetsize);

        apiset = newapiset;

        apisetva = *va;

        Status = add_mapping(bs, mappings, *va, apiset, page_count(apisetsize), LoaderSystemBlock);
        if (EFI_ERROR(Status)) {
            print_error("add_mapping", Status);
            return Status;
        }

        *va = (uint8_t*)*va + (page_count(apisetsize) * EFI_PAGE_SIZE);

        dll->Free(dll);
    }

    return EFI_SUCCESS;
}

static bool search_api_set_80(wchar_t* dll, wchar_t* newname) {
    API_SET_NAMESPACE_ARRAY_80* arr = (API_SET_NAMESPACE_ARRAY_80*)apiset;
    wchar_t n[MAX_PATH];
    unsigned int len = 0;

    {
        wchar_t* s = &dll[4];
        wchar_t* o = n;

        while (s) {
            if (*s == '.')
                break;
            else if (*s >= 'A' && *s <= 'Z')
                *o = *s - 'A' + 'a';
            else
                *o = *s;

            s++;
            o++;
            len++;
        }
    }

    for (unsigned int i = 0; i < arr->Count; i++) {
        wchar_t* name = (wchar_t*)((uint8_t*)apiset + arr->Array[i].NameOffset);
        bool found = true;
        API_SET_VALUE_ARRAY_80* val;

        if (arr->Array[i].NameLength != len * sizeof(wchar_t))
            continue;

        for (unsigned int j = 0; j < len; j++) {
            if (name[j] >= 'A' && name[j] <= 'Z') {
                if (name[j] - 'A' + 'a' != n[j]) {
                    found = false;
                    break;
                }
            } else if (name[j] != n[j]) {
                found = false;
                break;
            }
        }

        if (!found)
            continue;

        val = (API_SET_VALUE_ARRAY_80*)((uint8_t*)apiset + arr->Array[i].DataOffset);

        if (val->Count == 0)
            return false;

        for (unsigned int j = 0; j < val->Count; j++) {
            if (val->Array[j].ValueLength > 0) {
                memcpy(newname, (uint8_t*)apiset + val->Array[j].ValueOffset, val->Array[j].ValueLength);
                newname[val->Array[j].ValueLength / sizeof(wchar_t)] = 0;
                return true;
            }
        }

        return false;
    }

    {
        char s[255], *p;

        p = stpcpy_utf16(s, dll);
        p = stpcpy(p, " not found in API set array.\n");

        print_string(s);
    }

    return false;
}

static bool search_api_set_81(wchar_t* dll, wchar_t* newname) {
    API_SET_NAMESPACE_ARRAY_81* arr = (API_SET_NAMESPACE_ARRAY_81*)apiset;
    wchar_t n[MAX_PATH];
    unsigned int len = 0;

    {
        wchar_t* s = &dll[4];
        wchar_t* o = n;

        while (s) {
            if (*s == '.')
                break;
            else if (*s >= 'A' && *s <= 'Z')
                *o = *s - 'A' + 'a';
            else
                *o = *s;

            s++;
            o++;
            len++;
        }
    }

    for (unsigned int i = 0; i < arr->Count; i++) {
        wchar_t* name = (wchar_t*)((uint8_t*)apiset + arr->Array[i].NameOffset);
        bool found = true;
        API_SET_VALUE_ARRAY_81* val;

        if (arr->Array[i].NameLength != len * sizeof(wchar_t))
            continue;

        for (unsigned int j = 0; j < len; j++) {
            if (name[j] >= 'A' && name[j] <= 'Z') {
                if (name[j] - 'A' + 'a' != n[j]) {
                    found = false;
                    break;
                }
            } else if (name[j] != n[j]) {
                found = false;
                break;
            }
        }

        if (!found)
            continue;

        val = (API_SET_VALUE_ARRAY_81*)((uint8_t*)apiset + arr->Array[i].DataOffset);

        if (val->Count == 0)
            return false;

        for (unsigned int j = 0; j < val->Count; j++) {
            if (val->Array[j].ValueLength > 0) {
                memcpy(newname, (uint8_t*)apiset + val->Array[j].ValueOffset, val->Array[j].ValueLength);
                newname[val->Array[j].ValueLength / sizeof(wchar_t)] = 0;
                return true;
            }
        }

        return false;
    }

    {
        char s[255], *p;

        p = stpcpy_utf16(s, dll);
        p = stpcpy(p, " not found in API set array.\n");

        print_string(s);
    }

    return false;
}

static bool search_api_set_10(wchar_t* dll, wchar_t* newname) {
    // v6 schema matches the contract up to its final hyphen (HashedLength).
    // Do not require the final revision in the import to equal the schema name.
    auto* header = static_cast<API_SET_NAMESPACE_HEADER_10*>(apiset);
    if (!header || apisetsize < sizeof(*header) || header->Version != 6 ||
        header->Size > apisetsize || header->Size < sizeof(*header))
        return false;
    const size_t size = header->Size;
    if (header->ArrayOffset > size ||
        header->Count > (size - header->ArrayOffset) / sizeof(API_SET_NAMESPACE_ENTRY_10))
        return false;
    auto* arr = reinterpret_cast<API_SET_NAMESPACE_ENTRY_10*>(
        static_cast<uint8_t*>(apiset) + header->ArrayOffset);
    wchar_t n[MAX_PATH];
    size_t len = 0, prefix = 0;
    while (dll[len] && dll[len] != L'.' && len < MAX_PATH - 1) {
        wchar_t c = dll[len];
        if (c == L'-')
            prefix = len;
        n[len++] = c >= L'A' && c <= L'Z' ? c - L'A' + L'a' : c;
    }
    if (!prefix || len == MAX_PATH - 1)
        return false;
    for (unsigned int i = 0; i < header->Count; i++) {
        const auto& e = arr[i];
        if (e.HashedLength != prefix * sizeof(wchar_t) ||
            e.NameLength < e.HashedLength || e.NameOffset > size ||
            e.NameLength > size - e.NameOffset)
            continue;
        auto* name = reinterpret_cast<wchar_t*>(static_cast<uint8_t*>(apiset) + e.NameOffset);
        bool match = true;
        for (size_t j = 0; j < prefix; j++) {
            wchar_t c = name[j];
            if (c >= L'A' && c <= L'Z')
                c = c - L'A' + L'a';
            if (c != n[j]) {
                match = false;
                break;
            }
        }
        if (!match)
            continue;
        if (e.HostsOffset > size ||
            e.NumberOfHosts > (size - e.HostsOffset) / sizeof(API_SET_VALUE_ENTRY_81))
            return false;
        auto* val = reinterpret_cast<API_SET_VALUE_ENTRY_81*>(
            static_cast<uint8_t*>(apiset) + e.HostsOffset);
        // Only use the default host, not an importer-specific override.
        for (unsigned int j = 0; j < e.NumberOfHosts; j++) {
            if (val[j].NameLength != 0)
                continue;
            if (!val[j].ValueLength || val[j].ValueLength % sizeof(wchar_t) ||
                val[j].ValueLength / sizeof(wchar_t) >= MAX_PATH ||
                val[j].ValueOffset > size || val[j].ValueLength > size - val[j].ValueOffset)
                return false;
            memcpy(newname, static_cast<uint8_t*>(apiset) + val[j].ValueOffset, val[j].ValueLength);
            newname[val[j].ValueLength / sizeof(wchar_t)] = 0;
            return true;
        }
        return false;
    }
    char msg[255], *p;
    // Keep diagnostic buffer bounded even on malformed import names.
    if (len < 180) {
        p = stpcpy_utf16(msg, dll);
        stpcpy(p, " not found in API set array.\n");
        print_string(msg);
    }
    return false;
}

bool search_api_set(wchar_t* dll, wchar_t* newname, uint16_t version) {
    if (version == _WIN32_WINNT_WIN8)
        return search_api_set_80(dll, newname);
    else if (version == _WIN32_WINNT_WINBLUE)
        return search_api_set_81(dll, newname);
    else if (version == _WIN32_WINNT_WIN10)
        return search_api_set_10(dll, newname);
    else
        return false;
}
