"""Generate compact sorted C mutation metadata table from MewgenicsSaveEditor catalog.json."""
from __future__ import annotations

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_CATALOG = ROOT.parent / "MewgenicsSaveEditor" / "data" / "catalog.json"

CAT_MAP = {
    "body": 0,
    "head": 1,
    "tail": 2,
    "legs": 3,
    "eyes": 4,
    "eyebrows": 5,
    "ears": 6,
    "mouth": 7,
    "texture": 8,
}


def build(catalog_path: Path = DEFAULT_CATALOG, out_path: Path | None = None) -> int:
    if out_path is None:
        out_path = ROOT / "build" / "ah_catalog_data.h"
    out_path.parent.mkdir(parents=True, exist_ok=True)
    data = json.loads(catalog_path.read_text(encoding="utf-8"))
    muts = data["mutations"]
    rows: list[tuple[int, int, int]] = []
    for slot_name, entries in muts.items():
        cat = CAT_MAP[slot_name]
        for entry in entries:
            mid = int(entry["id"])
            flags = 0
            if entry.get("is_negative"):
                flags |= 1
            if entry.get("is_defect"):
                flags |= 2
            rows.append((cat, mid, flags))
    rows.sort(key=lambda r: (r[0], r[1]))
    # Deduplicate if any duplicate (cat, id) exists
    dedup: list[tuple[int, int, int]] = []
    for r in rows:
        if dedup and dedup[-1][0] == r[0] and dedup[-1][1] == r[1]:
            dedup[-1] = (r[0], r[1], dedup[-1][2] | r[2])
        else:
            dedup.append(r)

    lines = [
        "/* Auto-generated from catalog.json by tools/gen_catalog.py. Do not edit by hand. */",
        "#ifndef AH_CATALOG_DATA_H",
        "#define AH_CATALOG_DATA_H",
        "#include <stdint.h>",
        "",
        "#define AH_MUT_NEGATIVE 1u",
        "#define AH_MUT_DEFECT   2u",
        "",
        "typedef struct {",
        "    uint8_t cat;",
        "    int16_t id;",
        "    uint8_t flags;",
        "} AHMutationMeta;",
        "",
        f"#define AH_MUTATION_COUNT {len(dedup)}u",
        "static const AHMutationMeta ah_mutation_catalog[] = {",
    ]
    for i in range(0, len(dedup), 8):
        chunk = dedup[i : i + 8]
        lines.append(
            "    " + ", ".join(f"{{{c},{mid},{fl}}}" for c, mid, fl in chunk) + ","
        )
    lines.extend([
        "};",
        "",
        "static inline void ah_lookup_mutation(uint8_t cat, int32_t id, int* is_negative, int* is_defect) {",
        "    *is_negative = 0;",
        "    *is_defect = 0;",
        "    if (id < -32768 || id > 32767) return;",
        "    int lo = 0, hi = (int)AH_MUTATION_COUNT - 1;",
        "    while (lo <= hi) {",
        "        int mid = lo + (hi - lo) / 2;",
        "        const AHMutationMeta* e = &ah_mutation_catalog[mid];",
        "        if (e->cat == cat && (int32_t)e->id == id) {",
        "            *is_negative = (e->flags & AH_MUT_NEGATIVE) != 0;",
        "            *is_defect = (e->flags & AH_MUT_DEFECT) != 0;",
        "            return;",
        "        }",
        "        if (e->cat < cat || (e->cat == cat && (int32_t)e->id < id)) lo = mid + 1;",
        "        else hi = mid - 1;",
        "    }",
        "    /* Unknown negative or high defect IDs outside catalog default to non-defect unknown */",
        "}",
        "",
        "#endif",
    ])
    out_path.write_text("\n".join(lines) + "\n", encoding="ascii")
    print(f"Generated {len(dedup)} mutations -> {out_path}")
    return len(dedup)


if __name__ == "__main__":
    build()
