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


# JNC_BOOKS adds books past the first 25, spread over 40 more series, for big-library tests.
count = int(os.environ.get("JNC_BOOKS", "25"))
books = []
for i in range(count):
    part, num = i // 5 + 1, i % 5 + 1
    title = f"Ascendance of a Bookworm: Part {part} Volume {num}"
    serie = {"title": f"Ascendance of a Bookworm: Part {part}"}
    if i >= 25:
        k, num = (i * 7) % 40, (i - 25) // 40 + 1
        serie = {"title": f"Big Series {k:02d}"}
        title = f"Big Series {k:02d} Volume {num}"
    if i == 1:
        title = "Héros “Quoted” \u2019s: Vol/2"  # escapes, UTF-8 and FAT-illegal characters
        serie = {"title": "Héros “Quoted”"}
    book = {
        "volume": {"id": f"vol{i:02d}", "title": title, "shortTitle": f"Short {i}",
                   "description": "x" * (5000 if os.environ.get("BIG_BOOKS") else 400), "number": num},
        "serie": serie,
        "status": "PREORDER" if i == 3 else "OWNED",
        "purchased": f"2026-01-{i + 1:02d}T00:00:00Z",
    }
    if i == 24:
        del book["serie"]  # no series: the name comes from the title
    books.append(book)
# J-Novel Club's own order is not by series: newest purchase first here.
books.reverse()

write(os.path.join(JNC, "auth", "login?format=json"), json.dumps({"id": "tok123", "ttl": "PT1H"}))
for limit in (1, 2, 4, 8):
    for skip in range(0, count + 5):
        page = books[skip:skip + limit]
        write(os.path.join(JNC, "me", f"library?include=serie&format=json&skip={skip}&limit={limit}"),
              json.dumps({"books": page, "pagination": {"limit": limit, "skip": skip,
                                                        "lastPage": skip + limit >= len(books)}}))
for b in books:
    vid = b["volume"]["id"]
    link = f"https://dl.test/{vid}.epub" if vid != "vol04" else "/file/not-an-epub"
    downloads = [{"type": "PDF", "link": "https://dl.test/x.pdf"}, {"type": "EPUB", "link": link}]
    if b["status"] == "PREORDER":
        downloads = []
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
