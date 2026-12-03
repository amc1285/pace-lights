# Pre-build step: turns web/control.html into src/web_page.h so the control
# page is baked into the firmware (no separate file upload needed).
import gzip
import os

try:
    Import("env")  # noqa: F821  (PlatformIO)
    root = env["PROJECT_DIR"]  # noqa: F821
except Exception:
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

src = os.path.join(root, "web", "control.html")
dst = os.path.join(root, "PaceLights", "web_page.h")

with open(src, "rb") as f:
    data = gzip.compress(f.read(), 9)

lines = []
for i in range(0, len(data), 20):
    lines.append("  " + ",".join(str(b) for b in data[i:i + 20]) + ",")

with open(dst, "w") as f:
    f.write("// Generated from web/control.html by tools/embed_page.py. Do not edit.\n")
    f.write("#pragma once\n#include <Arduino.h>\n")
    f.write(f"const size_t CONTROL_PAGE_GZ_LEN = {len(data)};\n")
    f.write("const uint8_t CONTROL_PAGE_GZ[] PROGMEM = {\n")
    f.write("\n".join(lines))
    f.write("\n};\n")
print(f"embed_page: {len(data)} bytes gzipped -> PaceLights/web_page.h")
