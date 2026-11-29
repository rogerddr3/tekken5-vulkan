"""Generate the Vulkan pNext feature structure cases used when cloning device creation info."""
from pathlib import Path
import re
import sys

header = Path(sys.argv[1]).read_text(encoding="utf-8")
structures = set(re.findall(r"typedef struct (VkPhysicalDevice\w*Features\w*)\s*\{", header))
enumerators = re.findall(r"\bVK_STRUCTURE_TYPE_([A-Z0-9_]+)\s*=\s*[0-9]", header)
by_name = {name.replace("_", "").lower(): name for name in enumerators}
with Path(sys.argv[2]).open("w", encoding="ascii") as output:
    for structure in sorted(structures):
        name = by_name.get(structure[2:].lower())
        if name:
            output.write(f"case VK_STRUCTURE_TYPE_{name}: len=sizeof({structure}); break;\n")
