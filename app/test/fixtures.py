"""Writes a fake J-Novel Club (and SD card) for the dessen desktop runner.

usage: python3 fixtures.py <net_root> <fs_root> [optimizer]
"""
import json, os, sys, zipfile, io

net, fs = sys.argv[1], sys.argv[2]
optimizer = len(sys.argv) > 3
JNC = os.path.join(net, "labs.j-novel.club", "app", "v2")


def write(path, data, status=None):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data if isinstance(data, bytes) else data.encode())
    if status:
        with open(path + ".status", "w") as f:
            f.write(str(status))


def epub():
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w") as z:
        z.writestr(zipfile.ZipInfo("mimetype"), "application/epub+zip", compress_type=zipfile.ZIP_STORED)
        z.writestr("META-INF/container.xml", "<container/>")
    return b.getvalue()


books = []
for i in range(25):
    title = f"Ascendance of a Bookworm: Part {i // 5 + 1} Volume {i % 5 + 1}"
    if i == 1:
        title = "Héros “Quoted” \u2019s: Vol/2"  # escapes, UTF-8 and FAT-illegal characters
    books.append({
        "volume": {"id": f"vol{i:02d}", "title": title, "shortTitle": f"Short {i}",
                   "description": "x" * (5000 if os.environ.get("BIG_BOOKS") else 400), "number": i},
        "status": "PREORDER" if i == 3 else "OWNED",
    })

write(os.path.join(JNC, "auth", "login?format=json"), json.dumps({"id": "tok123", "ttl": "PT1H"}))
for limit in range(1, 11):
    for skip in range(0, 30):
        page = books[skip:skip + limit]
        write(os.path.join(JNC, "me", f"library?format=json&skip={skip}&limit={limit}"),
              json.dumps({"books": page, "pagination": {"limit": limit, "skip": skip,
                                                        "lastPage": skip + limit >= len(books)}}))
for i, b in enumerate(books):
    vid = b["volume"]["id"]
    link = f"https://dl.test/{vid}.epub" if i != 4 else "/file/not-an-epub"
    downloads = [{"type": "PDF", "link": "https://dl.test/x.pdf"}, {"type": "EPUB", "link": link}]
    write(os.path.join(JNC, "me", "library", "volume", f"{vid}?format=json"), json.dumps({"downloads": downloads}))
    write(os.path.join(net, "dl.test", f"{vid}.epub"), epub())
write(os.path.join(net, "labs.j-novel.club", "file", "not-an-epub"), "<html>nope</html>")

cfg = {"email": "me@example.com", "password": "pw", "server": "", "optimizer_key": "",
       "use_server": "off", "api_base": "https://labs.j-novel.club", "server_key": ""}
if optimizer:  # an optimizer that is down: downloads must fall back to J-Novel Club
    cfg.update(server="https://opt.test", optimizer_key="k", use_server="on", api_base="https://opt.test",
               server_key="k")
write(os.path.join(fs, "app", "config.json"), json.dumps(cfg))
# Already on the card, under the name the old catalog used.
write(os.path.join(fs, "J-Novel Club", "Ascendance of a Bookworm_ Part 1 Volume 1.epub"), epub())
