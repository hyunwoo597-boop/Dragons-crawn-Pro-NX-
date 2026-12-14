"""Generate only local preview labels and known IDs from the existing editor."""
import json
from pathlib import Path
db=json.loads(Path("labels.json").read_text(encoding="utf8"))
names=[db["items"][str(i)] for i in range(187,489)]
ids=set(map(int,db["specs"]))
assert all(names) and min(ids)>=0 and max(ids)<0xffff
Path("preview_db.h").write_text("""#pragma once
// Generated from the handoff editor/db.json. Keep the original GPL v2 license.
#include <array>
#include <string_view>
namespace dcgift {
inline constexpr std::array<std::string_view,302> names={
%s};
inline constexpr std::array<bool,%d> known={%s};
}
"""%(",\n".join(json.dumps(s,ensure_ascii=False) for s in names), max(ids)+1, ",".join(str(int(i in ids)) for i in range(max(ids)+1))),encoding="utf8")
