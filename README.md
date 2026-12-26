<img src="assets/hunter.svg" width="96" alt="Hunter icon: a red drop-shaped lens with a dagger handle">

# Hunter

Fast file search for Windows, by bloodtools. Written in [Blood](https://github.com/anomalyco/blood).

Press **Ctrl+Space**, type part of a name, press **Enter**.

> **Early pre-release.** Hunter works, but it isn't finished. See [what's missing](#whats-missing).

## Use it

Download the zip from the releases page, extract it and double-click `hunter.exe`. The search window opens, and Hunter's icon appears by the clock. From then on:

- **Ctrl+Space** opens quick search anywhere.
- **Click the icon** to open the search window. Closing that window leaves quick search running. Both search the same index, so it is only in memory once.
- **Right-click the icon** to choose whether Hunter starts when you sign in, or to quit. Windows may tuck the icon under the **^** arrow; drag it out to keep it in view.

Hunter starts when you sign in unless you turn that off. If another app already uses Ctrl+Space, Hunter says so and takes the shortcut once it's free.

## Settings

Click the gear in the search window, or press **Ctrl+,**. Quick search follows the same settings.

- **Theme:** start from one of eleven themes, change any color, and save the result under a name of your own.
- **Folders to search:** switch drives off, and add folders, network shares such as `\\server\share`, or file lists.
- **What to leave out:** hide every folder with some name, such as `node_modules` or `build-*`, or a single folder such as `D:\Backups`, with everything in it. Leave out files by pattern, such as `*.tmp`, keep to some kinds of file only, or skip hidden and system items.
- **How searches work:** make capitals, accents, whole words or the full path count in every search, use regular expressions, or write AND, OR, NOT and round brackets. Give long searches a word of your own: `photos:` can stand for `ext:jpg;png size:>1mb`.
- **Columns:** choose what the list shows: folder, size, dates, type, attributes, and how often you opened a file from Hunter.
- **How folders are shown:** show full paths, or give folders your own names, so `C:\my stuff\photos` reads `my stuff\photos`. Names only change what you see: opening, copying and searching use the real path.
- **Quick search:** turn it off, so Hunter ends when you close the window, choose other keys than Ctrl+Space, and choose whether Hunter starts when you sign in.
- **In Windows:** add "Search with Hunter" to the menu of folders, and open file lists with Hunter.
- **Other programs and computers:** let browsers, FTP programs and tools made for Everything search with Hunter. See [below](#from-other-programs-and-computers).
- **History:** stop remembering recent searches.
- **Drawing:** use the graphics card. This is off by default, because some graphics drivers keep the processor busy while Hunter does nothing.

### Network folders

Hunter indexes a share once and searches that index, so searching stays fast and works while the server is off. Files changed by others usually show up within seconds; Hunter also rescans shares every half hour, for servers that don't report changes. If a server can't be reached, Hunter keeps showing the files it had and says so.

### File lists

A file list is a table of paths, sizes and dates, in the EFU format that Everything uses. Add one in Settings to search a drive that isn't connected, such as an old backup disk or a DVD. To make one, search for `D:\` and press **Ctrl+S**, or use `--export` below.

### From other programs and computers

All of this is off until you switch it on in Settings.

- **From a browser:** open `http://localhost:8080` to search, look through folders and open files. Add `json=1` to an address to get the results as data. Addresses and data are those of Everything's HTTP server, so tools made for it work.
- **From an FTP program:** connect to `localhost` on port 2121. It is read-only. Programs that can use an Everything ETP server can search there too.
- **Programs made for Everything:** launchers and tools that ask Everything for results get them from Hunter. Everything itself can't start while this is on. If Everything is already running, it keeps answering until you close it. How often a file was opened can't be read or set this way.

Only this computer can connect, unless you let others in. That needs a name and a password, and whoever has them can see and read every file Hunter searches; you can switch downloads off. **Nothing is encrypted**, so use this only on a network you trust, never over the internet. Hunter keeps no copy of the password itself, only a salted hash. These searches don't look inside files; use Hunter's own window for that.

### How Hunter keeps up

Hunter reads your drives once. After that, Windows tells it what changes, and when you start Hunter again it asks the drive what changed in the meantime. That takes well under a second, so new files are there right away. Drives that don't keep track of changes, such as USB sticks and network shares, are read again now and then.

## From a terminal

```powershell
hunter --background                 # stay by the clock and wait for Ctrl+Space, searching every built-in drive
hunter --window                     # open the full search window
hunter "C:\Program Files" ext:exe   # print matching paths
hunter --export big.csv "D:" "size:>1gb"   # save matches as a table; .txt saves only the paths
hunter --export disk.efu "D:" "*"   # save a file list of a whole drive
hunter --start-at-sign-in off       # don't start when you sign in ("on" to start)
```

Options that begin with one dash are named as in Everything, and tell the Hunter that is already running what to show:

```powershell
hunter -s "ext:pdf invoice" -sort date-modified-descending
hunter -path "D:\Work" -s budget           # search below a folder
hunter -select "D:\Work\budget.xlsx" -s budget
hunter -filelist "old disk.efu"            # look through a file list in a window of its own
hunter -create-file-list disk.efu "D:"
hunter -rescan-all                         # read all drives again now
hunter -help                               # all options
```

`--background` and `--window` also take a folder to search instead of the ones in Settings, or several separated by `|`, as in `"D:\Work|E:"`. A window opened with `--window` runs on its own, with its own copy of the index. Leave off a drive's final backslash: Windows misreads `\"`. Network and removable drives are searched only when you add them. The first scan can take a minute or more on large drives; Hunter opens right away and shows each drive's files as soon as that drive is done. After that, it opens from saved indexes in `%LOCALAPPDATA%\bloodtools\Hunter`, which holds file names, sizes and dates, never file contents.

## Keys

| Key | Action |
|---|---|
| Ctrl+Space | Show or hide quick search |
| Enter or double-click | Open what is selected |
| Ctrl+Enter | Show it in Explorer |
| Ctrl+Shift+C | Copy its full path |
| Right-click, menu key or Shift+F10 | Windows' own menu for it: Open with, Copy, Delete, Properties and so on |
| Shift or Ctrl with a click or arrow key | Select several (window only, like everything below) |
| Ctrl+A | Select all results |
| Ctrl+C, Ctrl+X | Copy or cut the files themselves, to paste in Explorer |
| Delete, Shift+Delete | Move to the Recycle Bin after asking, or delete for good |
| F2 | Rename in place, or with several selected, give them all new names with a pattern |
| Alt+Enter | Properties |
| Alt+P | Show or hide the preview |
| Ctrl+D | Save this search, or remove it |
| Ctrl+H | Show saved and recent searches, and a form that builds a search for you |
| Ctrl+S | Save the results, or the selected ones, as a table, a file list or plain paths |
| Ctrl+, | Open or close Settings |
| Esc | Hide quick search |

Ctrl+A, Ctrl+C, Ctrl+X and Delete act on files once you've clicked a result or moved to one with the arrow keys. Before that, they edit the search as usual. Whatever you type always goes to the search.

**Pictures** and **Preview** at the bottom of the window show results as thumbnails, and what the selected file looks like. You can also drag results to other programs.

## Search

| Type | To find |
|---|---|
| `march report` | names containing both words |
| `jpg \| png` | names containing either |
| `!draft` | names without the word; `!` works in front of anything below too |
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
| `dm:today`, `dm:7d`, `dm:lastmonth` | when it was last modified, in your local time; `dc:` is when it was created, `da:` when it was last opened |
| `dm:2026-12`, `dm:>=2026-12-24`, `dm:2025..2026` | exact days, months, years and ranges |
| `dm:24/12/2026` | dates as your country writes them |
| `attrib:h` | hidden files; `r` is read-only, `s` system, `a` archive, `c` compressed and so on |
| `file:`, `folder:` | only files, or only folders |
| `empty:` | folders with nothing in them |
| `dupe:`, `sizedupe:` | items whose name, or files whose size, turns up more than once anywhere Hunter searches |
| `ext:docx;pdf content:plan` | text inside files, including Word, Excel, PowerPoint, OpenDocument, EPUB and PDF |
| `width:>=1920`, `dimensions:800x600`, `orientation:portrait` | sizes of pictures and video |
| `artist:`, `album:`, `title:`, `genre:`, `comment:`, `track:` | tags of music and other files |
| `regex:^img_\d+` | a regular expression, matched against the name |
| `regex:"cat\|dog"` | quote patterns that contain spaces, `\|`, `<` or `>` |

<details>
<summary>Everything else you can type</summary>

| Type | To find |
|---|---|
| `diacritics:résumé` | accents count; without it `resume` finds `résumé` too |
| `path:`, `case:`, `ww:`, `regex:`, `diacritics:`, `wildcards:` | ways to read what follows. They combine, as in `case:path:Work`, apply to a group, as in `case:<A \| B>`, and can be switched off with `no`, as in `nocase:` |
| `wfn:notes.txt`, `exact:` | the whole name |
| `infolder:"C:\My Work"`, `nosubfolders:` | the same as `parent:` |
| `child:*.jpg`, `childcount:>100`, `childfilecount:0`, `childfoldercount:` | folders by what is directly in them |
| `parents:<3`, `root:` | how many folders deep something is, and the drives themselves |
| `size:empty`, `tiny`, `small`, `medium`, `large`, `huge`, `gigantic` | sizes in words |
| `dc:>dm:` | compares two dates of the same file |
| `namepartdupe:`, `dmdupe:`, `dcdupe:`, `attribdupe:` | items that share their name without its ending, a date or their attributes |
| `type:"text document"` | the type Explorer shows |
| `filelist:"a.txt\|b.txt"` | any of these exact names |
| `shell:downloads` | inside one of Windows' own folders, wherever it is |
| `rc:today` | changed on disk while Hunter was running |
| `runcount:>3`, `dr:lastweek` | how often you opened something from Hunter, and when last |
| `count:100` | only the first 100 results |
| `utf8content:`, `utf16content:`, `utf16becontent:`, `ansicontent:` | text inside files in one encoding |
| `quot:`, `lt:`, `gt:`, `amp:`, `#65:`, `#x41:` | characters that otherwise mean something |

These follow Everything 1.4, so searches written for it work here.

</details>

## Themes

Pick and edit themes in Settings. Each theme you save is a small text file in `%LOCALAPPDATA%\bloodtools\Hunter\themes`. To share one, send the file; to use someone else's, put it in that folder. [`themes/ember.theme`](themes/ember.theme) is an example.

## What's missing

- Folders that need administrator rights, such as `C:\Program Files\WindowsApps`, are skipped. Hunter tells you when that happens.
- The first scan reads folders one by one, instead of the drive's own file table as Everything does with administrator rights. That makes the first scan slower; afterwards both keep up from the drive's record of changes.
- Hunter can answer Everything on another computer, but can't connect to one itself. Add that computer's shared folders in Settings instead.
- `content:` skips files that are only online, because reading them would download them. Older Office files, PDF, RTF and mail are read with the text filters in Windows. Name some file types first: reading every file on a drive is slow.
- Recent searches are the last 20 you opened a result from. They stay on this computer, in `%LOCALAPPDATA%\bloodtools\Hunter\searches.txt`; clear them under **Searches**, or turn them off in Settings.
- Drive letters mapped to a network share work, but only in the account that mapped them. A `\\server\share` path is safer.
- `dupe:` and `sizedupe:` compare names and sizes, not contents, so check files before deleting any. `dupe: sizedupe:` finds files that have a namesake and a file of equal size, which may be two different files.
- `empty:` leaves out folders Hunter couldn't read and links to other folders, because it doesn't know what they hold.
- Folders you leave out in Settings are left out of the window and quick search. A search from a terminal covers everything in the folder you name.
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
