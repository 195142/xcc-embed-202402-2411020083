"""把 lab7 打成交付 zip：固件工程（不含 Keil 中间产物）、上位机、网页、测试、报告、截图。"""
import os
import zipfile

root = os.path.dirname(os.path.abspath(__file__))
out = os.path.join(root, "lab7_串口上报与手机网页监测_交付.zip")

SKIP_DIRS = {"Objects", "Listings", "DebugConfig", "RTE", "__pycache__", "_dl",
             "logs", ".edge-profile", ".edge-profile2", ".edge-profile3",
             "_build", ".git"}
SKIP_EXT = (".o", ".d", ".lst", ".dep", ".crf", ".axf.tmp", ".bak", ".uvguix")
SKIP_FILES = {"desk_debug.png"}


def keep(path):
    name = os.path.basename(path)
    if os.path.abspath(path) == out:
        return False
    if name in SKIP_FILES:
        return False
    if name.endswith(SKIP_EXT):
        return False
    if name.startswith(".edge"):
        return False
    return True


if os.path.exists(out):
    os.remove(out)
n = 0
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for base, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if d not in SKIP_DIRS and not d.startswith(".edge"))
        for f in sorted(files):
            p = os.path.join(base, f)
            if not keep(p):
                continue
            rel = os.path.relpath(p, root).replace("\\", "/")
            z.write(p, "lab7/" + rel)
            n += 1
print("zip:", out)
print("files:", n, "size: %.1f MB" % (os.path.getsize(out) / 1e6))
