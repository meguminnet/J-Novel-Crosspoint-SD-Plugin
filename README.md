
# J-Novel Club Crosspoint Plug-In

Download the EPUBs you own on J-Novel Club straight to the reader. This only
fetches volumes already in your library; it does not order books or buy coins.

This plugin has relied on https://github.com/Anpanator/jnc-downloader and uses the same license.

## New with firmware that runs dessen apps

Newer CrossPoint firmware can run small apps from the SD card ("dessen"
apps). On that firmware the plugin runs its own app, which adds:

- **Sign in on the reader.** Type your J-Novel Club email and password with
  the reader's keyboard; the web page is no longer needed to get started.
- **Your whole library, by series.** The app reads your full library once,
  keeps it on the SD card, and lists it by series from A to Z, with each
  series' volumes in order. Later starts show it at once.
- **New purchases found on their own.** Each start checks for new purchases
  and updates the list; **Refresh library** does it by hand.
- **Always the EPUB.** The app picks the EPUB download (never a PDF) and
  checks that the file really is an EPUB before keeping it.
- **Books on the card are marked.** Volumes already in `/J-Novel Club/` show
  **On reader**, and Confirm opens them. Preorders are marked too.
- **Optimizer switch on the reader**, and if the optimizer server doesn't
  answer, the download comes straight from J-Novel Club instead of failing.
- **Expired sign-ins are renewed** without any action from you.

Older firmware ignores the app and keeps working as before. Details are in
[the app's section](#on-the-reader-with-firmware-that-runs-dessen-apps-preview)
below.

## Set up (once, from a browser)

With firmware that runs dessen apps you can skip this and sign in on the reader
instead (**Settings and account → Sign in to J-Novel Club**). The optimizer
server's URL and password are still set here.

1. Open the device web page → **Settings** → the J-Novel Club card.
2. Enter your J-Novel Club email and password.
3. Optional: the URL of your EPUB optimizer server ([Matcha-Epub-Optimizer](https://github.com/meguminnet/Matcha-Epub-Optimizer)) and
   the **Optimizer password** it was started with. Leave the URL blank to
   download straight from J-Novel Club.
   **Use the optimizer server** is off by default, so entering a URL alone
   does not route downloads through it: tick it to use the server. It turns
   the server on or off without clearing its URL and password: untick it to
   download straight from J-Novel Club (for example while the server is
   down), tick it to go back. It takes
   effect right away, on the reader too, without pressing Save.
4. Tap **Test** (it checks the J-Novel Club sign-in, and the optimizer password
   if you set a server), then **Save**.

## Direct or through the optimizer

| | Blank server URL, or the optimizer switched off | With the optimizer server in use |
|---|---|---|
| Downloads from | J-Novel Club | your server, which fetches from J-Novel Club |
| File | the original EPUB | images shrunk, fonts stripped (server settings) |
| Format check | on the reader: none, the first download J-Novel Club lists is saved as-is; from the browser: the EPUB is picked, PDF-only volumes are skipped | only valid EPUBs are delivered; PDF-only volumes are refused |

Without a server, a volume J-Novel Club offers only as a PDF (manga, for
example) could be saved from the reader under an `.epub` name and fail to
open. Sending it from the browser page skips it instead. Only the optimizer
server checks that the file itself is a valid EPUB.

## Use

### On the reader: your whole library, 10 volumes a page

1. On the reader, go to **Plugins → J-Novel Club** (from the home screen).
2. Pick **Latest 10** for your ten newest volumes, or **Older volumes** to page
   through everything else, ten at a time, with **Next page** and
   **Previous page**. Each row shows the volume's full title with its short
   title underneath. Press Confirm (or tap) to download a volume as an EPUB to
   `/J-Novel Club/` on the SD card.

The reader always downloads the first file J-Novel Club lists for a volume. For
some manga that is a PDF, which would be saved under an `.epub` name and won't
open. If that happens, use **Send** on the browser page instead (it picks the
EPUB), or use the optimizer server, which delivers only valid EPUBs.

Hidden series don't apply on the reader. The reader's list is always newest
first and always shows everything; hiding, searching by series and
multi-select are on the browser page (below).

How the paging works: the firmware asks for pages by number, while J-Novel Club
wants "skip this many volumes". With ten volumes a page the skip is the page
number with a zero added (page 2 skips 20), which needs no arithmetic. That
gives the older volumes from the 11th on; **Latest 10** covers the first ten.

### On the reader, with firmware that runs dessen apps (preview)

Newer CrossPoint firmware can run small apps from the SD card ("dessen" apps).
On that firmware the plugin opens its own app (`app.bin`) instead of the list
above. Older firmware ignores `app.bin` and keeps the list above.

1. Go to **Plugins → J-Novel Club**.
2. The first time, choose **Settings and account → Sign in to J-Novel Club**
   and type your email and password with the reader's keyboard. They are saved
   to the same `config.json` the web page uses, so you can also sign in from
   the web page as before. The password shows on screen while you type.
3. The first time, the app reads your whole library from J-Novel Club and
   saves it on the card (in the plugin's folder), so later starts show it at
   once. A large library takes a while to read; the screen shows how many
   volumes it has read so far and does not respond until it ends. Up to 1,700
   volumes are kept.
4. Your library is listed by series, A to Z, with the number of volumes in
   each. Press Confirm on a series to see its volumes in order; Back returns to
   the series list. Press Down on the last row (or swipe up) for the next page,
   Up on the first row (or swipe down) for the previous one.
5. Each time the app starts it checks J-Novel Club for new purchases and, if
   there are any, reads the library again. **Refresh library** (it shows when
   the list was last read) does the same by hand, for example to update
   preorders that have since been released.
6. Press Confirm on a volume to download it to `/J-Novel Club/`. The app picks
   the EPUB (never a PDF) and checks that the file really is an EPUB before
   keeping it. Volumes already on the card are marked **On reader**; Confirm
   opens them. Volumes marked **Preorder** can't be downloaded until they are
   released.
7. **Settings and account** also turns the optimizer server on or off. The
   server's URL and password are still set on the web page. If the optimizer
   doesn't answer, the app downloads straight from J-Novel Club and says so.

While a volume downloads, or the app checks for new purchases, the screen does
not respond and there is no progress bar; the firmware does not offer either to apps yet. If the
`/J-Novel Club/` folder doesn't exist, books are saved at the top of the card
(apps can't create folders yet).

To build `app.bin` yourself, see `app/Makefile` (it needs a
[dessen](https://github.com/Free-Ink/dessen) checkout matching your firmware
and PlatformIO's RISC-V toolchain); `make test` runs the app against a fake
J-Novel Club in dessen's desktop runner.

### From the browser: your full library

1. On the J-Novel Club card, under **Library**, tap **Load library**.
2. Your volumes are grouped by series. Open a series to see its volumes, in
   order. Volumes already in `/J-Novel Club/` are marked **On the reader**.
3. Search by series or volume name, sort by series name or by most recent
   purchase, or show only volumes that aren't on the reader yet.
4. **Hide this series** tucks away series you don't need; tick **Show hidden
   series** to see them again. This only affects the web page, not the
   reader's list.
5. Tap **Send** on a volume, or tick several (**Select the … not on the
   reader** ticks a whole series' missing volumes) and tap **Send selected**.
   The reader downloads them to `/J-Novel Club/` on the SD card. Keep the page
   open until the status line says they were sent.

## Notes

- If the optimizer server is unreachable, downloads from the browser page and
  from the older on-reader list fail; they don't fall back to J-Novel Club on
  their own. Untick **Use the optimizer server** to download directly until
  it's back. The dessen app falls back to J-Novel Club by itself.
- Through the optimizer, the first download of a volume may take a while
  while the server works; repeats are instant.
- Sign-in only works with an account created directly on J-Novel Club. Accounts
  that log in through Google or Facebook can't use this plugin.
- Preorders and volumes not released yet have nothing to download, so they fail
  with a download error. Through the optimizer, so do volumes J-Novel Club only
  offers in another format (such as PDF), and files that aren't valid EPUBs or
  are unsafe to unpack; nothing is saved.
- After updating the plugin, open the web card once: it updates your saved
  settings for this version (the device can't download until it has). If you
  use a server and see a request for the optimizer password, add it and Save.
- Using a server needs [Matcha-Epub-Optimizer](https://github.com/meguminnet/Matcha-Epub-Optimizer) from the same release or later: older
  servers don't answer the request the plugin now makes.
- Files sent from the browser replace characters the SD card can't store
  (`:` becomes ` -`). The reader's own downloads may name the same volume
  slightly differently; the page still recognizes either as **On the reader**.
- The page's choices (hidden series, sort) are kept in
  `library-prefs.json` in the plugin's folder.
- Your credentials and the optimizer password are stored in plain text on the
  SD card, so keep the card somewhere safe.

## Clear

Tap **Clear** on the web card, or delete `config.json` from the plugin's folder.
