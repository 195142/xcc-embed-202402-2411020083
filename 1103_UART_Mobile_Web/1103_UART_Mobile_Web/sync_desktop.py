"""把 lab7 交付物同步到桌面「嵌入式/1102_USART_WEB_DHT11」，并在该目录重打 zip。"""
import os
import shutil
import zipfile

root = os.path.dirname(os.path.abspath(__file__))
dst = r"C:\Users\Administrator\Desktop\嵌入式\1102_USART_WEB_DHT11"

os.makedirs(dst, exist_ok=True)
for sub in ("docs", "shots"):
    os.makedirs(os.path.join(dst, sub), exist_ok=True)

# 1) 文档
shutil.copy2(os.path.join(root, "README.md"), os.path.join(dst, "README.md"))
shutil.copy2(os.path.join(root, "操作步骤.md"), os.path.join(dst, "操作步骤.md"))
report = "《实验七 串口上报与手机网页监测 实验报告》.docx"
shutil.copy2(os.path.join(root, report), os.path.join(dst, report))

# 2) 报告插图
figs = {
    "fig_system.png": "01_系统总体框图.png",
    "fig_frame.png": "02_上下行帧格式.png",
    "fig_seq.png": "03_采集轮询校时时序.png",
    "fig_state.png": "04_传感器状态判定.png",
}
for src, name in figs.items():
    shutil.copy2(os.path.join(root, "figure", src), os.path.join(dst, "docs", name))

# 3) 截图
for name in sorted(os.listdir(os.path.join(root, "shots"))):
    if name.lower().endswith(".png"):
        shutil.copy2(os.path.join(root, "shots", name), os.path.join(dst, "shots", name))

# 4) 上位机与网页（排除缓存与样例日志）
host_dst = os.path.join(dst, "host")
if os.path.exists(host_dst):
    shutil.rmtree(host_dst, ignore_errors=True)
shutil.copytree(
    os.path.join(root, "host"), host_dst,
    ignore=shutil.ignore_patterns("__pycache__", "logs", "_dl", "*.pyc", "_debug.html"),
    dirs_exist_ok=True,
)

# 5) 固件工程（完整 Drivers/CMSIS，排除 Keil 中间产物）
proj = os.path.join(root, "UartDhtLab")
proj_dst = os.path.join(dst, "UartDhtLab")
if os.path.exists(proj_dst):
    shutil.rmtree(proj_dst, ignore_errors=True)
shutil.copytree(
    proj, proj_dst,
    ignore=shutil.ignore_patterns("Objects", "Listings", "DebugConfig", "RTE",
                                  "__pycache__", "*.uvguix", "*.bak", "*.dep",
                                  "*.o", "*.d", "*.crf", "*.lst"),
    dirs_exist_ok=True,
)
for name in ("UartDhtLab.axf", "UartDhtLab.hex", "UartDhtLab.bin"):
    shutil.copy2(os.path.join(root, name), os.path.join(proj_dst, name))
try:
    shutil.copy2(os.path.join(proj, "MDK-ARM", "UartDhtLab.uvprojx"),
                 os.path.join(proj_dst, "UartDhtLab.uvprojx"))
except PermissionError:
    print("warn: UartDhtLab.uvprojx 被占用，保留旧副本")

# 6) 构建与报告脚本
for name in ("build_armcc.sh", "build_report.py", "report_figs.py", "pack_zip.py", "sync_desktop.py"):
    shutil.copy2(os.path.join(root, name), os.path.join(dst, name))

# 7) 打包
out = os.path.join(dst, "1102_USART_WEB_DHT11_完整交付.zip")
if os.path.exists(out):
    os.remove(out)
skip = {"Objects", "Listings", "DebugConfig", "RTE", "__pycache__", "_dl", "logs"}
n = 0
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for base, dirs, files in os.walk(dst):
        dirs[:] = [d for d in dirs if d not in skip]
        for f in files:
            if f.endswith((".uvguix", ".bak", ".dep", ".iex", ".lst")) or f == os.path.basename(out):
                continue
            p = os.path.join(base, f)
            arc = os.path.join("1102_USART_WEB_DHT11", os.path.relpath(p, dst)).replace("\\", "/")
            z.write(p, arc)
            n += 1
print("synced ->", dst)
print("zip files:", n, "size: %.1f MB" % (os.path.getsize(out) / 1e6))
