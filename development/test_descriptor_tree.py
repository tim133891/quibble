#!/usr/bin/env python3
"""Compile the actual production RB-tree constructor on the host and verify links."""
from pathlib import Path
import subprocess
import tempfile
root = Path(__file__).resolve().parent.parent
source = (root / "src/mem.cpp").read_text()
begin = source.index("static RTL_BALANCED_NODE* build_descriptor_tree(")
end = source.index("static EFI_STATUS setup_win11_descriptor_tree(", begin)
implementation = source[begin:end]
header = r'''
#include <cstddef>
#include <cstdint>
#include <cassert>
#include <vector>
#include <iostream>
struct RTL_BALANCED_NODE {
    RTL_BALANCED_NODE* Left;
    RTL_BALANCED_NODE* Right;
    uintptr_t ParentValue;
};
struct MEMORY_ALLOCATION_DESCRIPTOR_WIN11 {
    RTL_BALANCED_NODE Node;
    uint32_t MemoryType;
    uint64_t BasePage, PageCount;
};
static_assert(sizeof(MEMORY_ALLOCATION_DESCRIPTOR_WIN11) == 48);
'''
checks = r'''
constexpr uintptr_t va = 0xffff800000000000ULL;
using D = MEMORY_ALLOCATION_DESCRIPTOR_WIN11;
static size_t visits;
static unsigned inspect(const std::vector<D>& d, RTL_BALANCED_NODE* ptr,
    RTL_BALANCED_NODE* parent, size_t lo, size_t hi, bool parent_red) {
    if (!ptr) { assert(lo == hi); return 1; }
    uintptr_t offset = reinterpret_cast<uintptr_t>(ptr) - va;
    assert(offset % sizeof(D) == 0);
    size_t i = offset / sizeof(D);
    assert(lo <= i && i < hi && i < d.size());
    const auto& n = d[i].Node;
    bool red = (n.ParentValue & 1) != 0;
    assert((n.ParentValue & ~uintptr_t(3)) == reinterpret_cast<uintptr_t>(parent));
    assert(!red || !parent_red);
    ++visits;
    unsigned l = inspect(d, n.Left, ptr, lo, i, red);
    unsigned r = inspect(d, n.Right, ptr, i + 1, hi, red);
    assert(l == r);
    return l + !red;
}
int main() {
    for (size_t count = 1; count <= 4096; ++count) {
        std::vector<D> d(count);
        unsigned red_level = 0;
        for (size_t n = count; n; n = (n-1)/2) ++red_level;
        auto* root = build_descriptor_tree(d.data(), va, 0, count, nullptr, 0, red_level);
        auto index = (reinterpret_cast<uintptr_t>(root) - va) / sizeof(D);
        assert(d[index].Node.ParentValue == 0);
        visits = 0;
        inspect(d, root, nullptr, 0, count, false);
        assert(visits == count);
    }
    std::cout << "PASS: 4096 production RB-tree sizes, parent links, address order and color invariants\\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / "descriptor.cpp"
    exe = Path(tmp) / "descriptor-test"
    cpp.write_text(header + implementation + checks)
    subprocess.run(["g++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror", "-fsanitize=undefined", "-fno-sanitize-recover=all", str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
