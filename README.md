<img src="assets/hunter.svg" width="96" alt="Hunter icon: a red drop-shaped lens with a dagger handle">

# Hunter

Fast file search for Windows, by bloodtools. Written in [Blood](https://github.com/anomalyco/blood).

Press **Ctrl+Space**, type part of a name, press **Enter**.

> **Early pre-release.** Hunter works, but it isn't finished. See [what's missing](#whats-missing).

## Use it

Download the zip from the releases page, extract it and double-click `hunter.exe`. The search window opens, and Hunter's icon appears by the clock. From then on:

- **Ctrl+Space** opens quick search anywhere.
- **Click the icon** to open the search window. Closing that window leaves quick search running.
- **Right-click the icon** to choose whether Hunter starts when you sign in, or to quit. Windows may tuck the icon under the **^** arrow; drag it out to keep it in view.

Hunter starts when you sign in unless you turn that off. To stop using the background app altogether, press **Quick search: on** in the window; Hunter then leaves it off until you press the button again. If another app already uses Ctrl+Space, Hunter says so and takes the shortcut once it's free.

You can also use a terminal:

```powershell
hunter --background                 # stay by the clock and wait for Ctrl+Space, searching every built-in drive
hunter --window                     # open the full search window
hunter "C:\Program Files" ext:exe   # print matching paths
hunter --export big.csv "D:" "size:>1gb"   # save matches as a CSV file
hunter --start-at-sign-in off       # don't start when you sign in ("on" to start)
```

`--background` and `--window` also take a folder to search, or several separated by `|`, as in `"D:\Work|E:"`. Leave off a drive's final backslash: Windows misreads `\"`. Network and removable drives are searched only when you name them. The first scan can take a minute or more on large drives; Hunter opens right away and fills in when it finishes. After that, it opens from a saved index in `%LOCALAPPDATA%\bloodtools\Hunter`, which holds file names, sizes and dates, never file contents.

| Key | Action |
|---|---|
| Ctrl+Space | Show or hide quick search |
| Enter or double-click | Open the selected item |
| Ctrl+Enter | Show it in Explorer |
| Ctrl+Shift+C | Copy its full path |
| Ctrl+D | Save this search, or remove it (window only) |
| Ctrl+H | Show saved and recent searches (window only) |
| Esc | Hide quick search |

## Search

| Type | To find |
|---|---|
| `march report` | names containing both words |
| `jpg \| png` | names containing either |
| `!draft` | names without the word |
| `<a b> \| c` | groups |
| `"two words"` | exact text |
| `*.mp3`, `s?ng*` | wildcards, matched against the whole name |
| `\music\ live` | a backslash searches the full path |
| `path:work` | a word anywhere in the full path |
| `parent:"C:\My Work"` | files and folders directly in that folder, not in subfolders |
| `case:README` | exact capitals, in names only |
| `ext:jpg;png` | file types |
| `pic:`, `doc:`, `audio:`, `video:`, `exe:`, `zip:` | kinds of file; `pic:cat` adds a word |
| `startwith:img`, `endwith:_final.docx` | how the name begins or ends |
| `ww:main` | a whole word, so `UI_main.png` but not `domain.txt` |
| `len:>100` | how long the name is |
| `size:>10mb`, `size:1mb..5mb` | file sizes; `kb` rounds up, as Explorer does |
| `dm:today`, `dm:7d`, `dm:lastmonth` | when it was last modified, in your local time |
| `dm:2026-12`, `dm:>=2026-12-24`, `dm:2025..2026` | exact days, months, years and ranges |
| `file:`, `folder:` | only files, or only folders |
| `empty:` | folders with nothing in them |
| `dupe:`, `sizedupe:` | items whose name, or files whose size, turns up more than once anywhere Hunter searches |
| `ext:txt content:plan` | text inside files, in any case |
| `regex:^img_\d+` | a regular expression, matched against the name |
| `regex:"cat\|dog"` | quote patterns that contain spaces, `\|`, `<` or `>` |

## Themes

`light`, `dark` and `dracula` are built in. You can also pass a theme file; [`themes/ember.theme`](themes/ember.theme) is an example.

```powershell
hunter --window "$HOME" "" themes\ember.theme
```

## What's missing

- Files added while Hunter was closed appear once its first background rescan finishes. Later changes show up within seconds.
- Folders that need administrator rights, such as `C:\Program Files\WindowsApps`, are skipped. Hunter tells you when that happens.
- Direct NTFS indexing is only a timing command so far, and needs an elevated terminal.
- `content:` reads plain text, so it doesn't look inside zip, Word or PDF files. It can't be combined with `|` or `!`, and skips files that are only online, because reading them would download them. Name some file types first: reading every file on a drive is slow.
- Recent searches are the last 20 you opened a result from. They stay on this computer, in `%LOCALAPPDATA%\bloodtools\Hunter\searches.txt`; clear them under **Searches**.
- `dupe:` and `sizedupe:` compare names and sizes, not contents, so check files before deleting any. `dupe: sizedupe:` finds files that have a namesake and a file of equal size, which may be two different files.
- `empty:` leaves out folders Hunter couldn't read and links to other folders, because it doesn't know what they hold.
- Accents count: `resume` doesn't find `résumé`.
- Windows on x64 only. The program isn't signed, so Windows may warn before running it.

## Build it

You need Blood 0.0.21, Clang 16 or newer with `lld-link`, Visual Studio Build Tools and a Windows SDK.

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1
```

This runs the tests and writes `dist\hunter.exe`.

## About

Released under the [MIT License](LICENSE). Licenses for the Blood code inside `hunter.exe` are in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

Hunter is an independent project with its own code and artwork. It isn't affiliated with or endorsed by voidtools, the makers of Everything.
