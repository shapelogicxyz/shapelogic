# Release notes

The changes in each ShapeLogic release, newest first. The installers for every
release are on the [GitHub releases page](https://github.com/shapelogicxyz/shapelogic/releases),
and [Install](https://shapelogic.xyz/docs/install/) says which file to download.

## [ShapeLogic v2.4](https://github.com/shapelogicxyz/shapelogic/releases/tag/v2.4) (12 December 2026)

### What's new

- **A pause keeps the move's work.** Deep in a big sliding search one move can take an hour or more. **Pause** now keeps the work done so far on the move under way, beside the moves already finished, and **Continue** goes on with that move from where the pause left it, so almost nothing is lost. The Details line says how much is kept, and **View ▸ Manage Cache and Autosave Files** shows it and can drop it to free the disk. Closing the window, quitting, or a computer shutting down keeps it the same way, with a **Saving** dialog that counts down while the work is written.
- **Pause at the end of the move.** When pausing now would still lose more than a minute of work, **Pause** asks whether to pause now or at the end of the move, and says what pausing now keeps and loses and about how long the move has left. Closing the window or quitting with a solve running always asks first, and **Close at End of Move** lets the search finish its move, then saves it and closes the window by itself. On the command line, `Ctrl-C` stops a sliding search at the end of its move, and a second `Ctrl-C` stops it at once.
- **Save never pauses a solve.** **File ▸ Save** and **Save As** write the file at once and the solve goes on. A flash says what the file holds of it: a sliding search as of its last finished move, an assembly solve as it stands.
- **Free Disk and Continue.** When a sliding search fills the disk it may use, it stops and asks **Cache Disk Full**, with each way on that applies: **Keep Going (Slower)** moves the older moves to the offload folder, and **Free Disk and Continue** carries the search on from where it is, keeping only the newest moves, in far less disk. The Efficiency mode box is gone: the Solver's choices now say plainly what each search keeps. **About the Search Types** explains them, a notice at 5 and 25 hours lists the other ways of searching that suit a long search, and **Change Choice** changes your answer while the switch waits.
- **Saved Search Found.** A paused search is carried on as the search it is. Change its options while it is paused (nested slides, vertical moves, optimized paths and so on) and **Continue** says so: it names the search found and the options that differ, before anything is searched.
- **See what changed since the last save.** Hover over the **●** after the puzzle's name for the first few unsaved changes, or click it for the whole list. Before closing, ShapeLogic lists what would be lost: solutions found, a finished solve, a game played by hand.
- **Save backups.** Each time ShapeLogic writes a puzzle file it keeps a copy, with a note of what changed, for 90 days, and it keeps the original before it first saves over a BurrTools file. **View ▸ Manage Save Files…** lists them by file, to restore one or open it as a copy. Opening a file now says what it repaired or couldn't read, and a file from BurrTools opens with unsaved changes, since saving rewrites it in ShapeLogic's format.
- **Merge 2 Puzzle Files.** **File ▸ Merge 2 Puzzle Files…** merges another copy of a puzzle into the open one: shapes and problems matched as you see them, solutions united, sliding and stacking games carried, all one undo step. A list shows what differs, so you choose what to take. `shapelogic_cli --merge` does the same on the command line. Read the [guide page](https://shapelogic.xyz/docs/merging-files/).
- **Remove swaps of similar pieces.** The Solver's **Manage solutions** menu has **Remove swaps of 2 similar pieces** and **Remove swaps of 2 or 3 similar pieces**. They remove the saved solutions that are another solution with one piece moved, or with two (or three) similar pieces trading places, counting the turns and mirror images the solver treats as the same. The first solution of each group in the list stays, a **Details** list says why each other one goes, and **Undo** brings them back. `shapelogic_cli --swaps 2|3` does the same on the command line. Read the [guide page](https://shapelogic.xyz/docs/solver-tab/#removing-swaps-of-similar-pieces).
- **Choosing a solution without the wait.** Choosing another solution in the Solutions list shows it at once, even for puzzles of big flat pieces that used to pause for a second or more: the pieces' meshes are made several times faster and kept once made, and the disassembly player draws the meshes already on screen.
- **Push a row of pieces.** On the Play tab and on the challenge page, keep dragging a sliding piece straight on and it pushes the pieces ahead of it toward the free space. A badge says how many moves the push makes, and each piece pushed counts as a move.
- **Tilted Square: the other tilts.** After a solve finishes, the Solver also tries the pieces at the tray's other tilts (straight, and 1 down 1 over to 1 down 6 over). Tabs over the Solutions list show each tilt with its count; choose one to see its assemblies drawn at that tilt, and **Use this tilt** sets the tray there. Read the [guide page](https://shapelogic.xyz/docs/puzzle-types/tilted-square/#the-other-tilts).
- **A notice when a change removes solutions.** Changing a shape that a problem uses removes that problem's solutions and restarts its paused solve. A notice now says which problems lost what, with **Undo** to take the change back.
- **The Cache Manager follows a running search.** A sliding or stacking search is listed from the moment you press **Solve**, in any window, with its size kept current, and **Abort and Delete…** stops it and deletes its files. The small `._` files macOS leaves beside files copied from a USB or network drive are no longer listed: they go with the search they belong to.

Many small bug fixes and improvements.

## [ShapeLogic v2.3](https://github.com/shapelogicxyz/shapelogic/releases/tag/v2.3) (4 December 2026)

### What's new

- **Carry a full search on in Efficiency mode, without starting over.** A sliding search that keeps every move can grow past what the disk holds. Pause it, tick **Efficiency mode** and press **Continue**: ShapeLogic asks, tells how much disk the switch needs, and carries the search on from where it is, with only the newest moves kept at each end. The search is then a search of the relaxed puzzle, where a small piece alone in an empty cell may sit anywhere in it, so a solution may take a few more moves than the fewest, and the note says how many at most. The search that kept every move is deleted by itself once the new search no longer needs it, and the app says how much disk that freed. **Abort** during the switch keeps the paused search.
- **Optimized paths searches take about half the disk.** A new search with **Allow Nested Slides** on a board of whole cells now stores each arrangement more compactly, and finishes a little sooner. A search paused in an earlier version is carried on as it was.
- **A clearer Choose Search Type.** The dialog says how Optimized Paths and Efficiency Mode fit together: Efficiency mode is Optimized Paths stored in far less disk, a search begun in Optimized Paths can be switched later, and Efficiency mode is the one to start in only for a search expected to be very long.
- **Play tab games are saved with the puzzle.** A sliding or stacking game you were playing comes back when you open the file again.
- **The Cache Manager knows the new searches.** A carried-on search is listed as the problem's Efficiency mode search, and the search it was made from is marked as deleted by itself.

Many small bug fixes and improvements.

## [ShapeLogic v2.2](https://github.com/shapelogicxyz/shapelogic/releases/tag/v2.2) (1 December 2026)

### What's new

- **The 8 Heart challenge.** The website has a new [challenge](https://shapelogic.xyz/challenge/): the three boards of Minoru Abe's 8 Heart, a nested sliding puzzle, to play in your browser with nothing to install, with the puzzle's own pictures and wooden tray. People have solved these boards by hand; no computer has found an optimal solution with a breadth-first search. Moves are counted as the Solver counts them, and each board has a leaderboard of the fewest moves: every solve of up to 1,000 moves is recorded, and any solve on a leaderboard can be replayed move by move or downloaded as a `.slmoves` file to watch in the Play tab. Read the [guide page](https://shapelogic.xyz/docs/challenge/).
- **Efficiency mode for long sliding searches.** Some sliding puzzles have so many pieces and moves that a search fills the disk long before it reaches the goal. Turn on **Efficiency mode** in the Solver tab (with **Allow Nested Slides**, on a puzzle whose every piece has a goal) and the search keeps only its newest three moves at each end on disk; when the two ends meet, it finds the shortest path through that point as two smaller searches. On boards made of whole cells each arrangement takes half the memory. A search paused without the mode can be carried on in it.
- **An offload folder for the oldest moves.** Choose a folder on a second disk in **Settings ▸ General ▸ Offload folder**, and a big sliding search moves its older moves there once the cache folder's disk is full. When the next move won't fit and no offload folder is set, ShapeLogic offers to choose one instead of stopping.
- **A signed Windows installer.** The Windows installer and the app are now signed through Microsoft's Artifact Signing, so Windows shows ShapeLogic's publisher when you install it.
- **Help when ShapeLogic can't start.** If its engine can't start, the window now says why and what to try, with **Try Again**, **Copy Details** and **View Logs**. **Help ▸ Copy Diagnostics** puts a report on the clipboard for a bug report (on Windows, with what Microsoft Defender and Smart App Control recorded about ShapeLogic's files), and a new [guide page](https://shapelogic.xyz/docs/windows-troubleshooting/) covers problems on Windows.
- **Steadier windows.** A window whose page crashes reloads and opens its puzzle again, and one that stops responding asks what to do. The step-by-step explorer's **Placements** and **Step** views show a long preparation with a **Cancel**, and **Pause** and **Abort** now stop a matrix build at once.

Many small bug fixes and improvements.

## [ShapeLogic v2.1](https://github.com/shapelogicxyz/shapelogic/releases/tag/v2.1) (23 November 2026)

### What's new

- **Tilted Square: tray puzzles on a turned grid.** **File ▸ New ▸ Tilted Square** makes a 2D tray packing puzzle whose grid of squares is turned inside the tray: 1 down and 2 over, 1 down and 3 over, and so on. ShapeLogic works out which turned cells lie wholly inside the tray: they make the board, and the pieces must fit on it (cells may stay empty). Set the tray's width and height, the slope, an **Allowance** that lets a cell reach a little past the edge as a real tray's slack does, and where the grid sits, in the board's new **Tilt & tolerance** section. Click or drag over the tray's squares to make walls, for notched corners, L shapes and crosses. Pieces are drawn on the turned grid with the tray standing straight, the 3D view shows the tray and its walls, and the Solver can keep pieces one face up (**Pieces may be turned over**). Try Triple Play (IPP34) by Goh Pit Khiam and Jerry Loo in the [demo](https://shapelogic.xyz/demo/?type=tilted), and read the [guide page](https://shapelogic.xyz/docs/puzzle-types/tilted-square/).
- **Tilted Square: every placement of the grid.** The placement with the most whole cells is not always the one the pieces fit. **Placements…** in **Tilt & tolerance** lists every board the turned grid can give in the tray, wherever it lies, each with its picture and its whole cells; **Count assemblies** solves a problem on each and shows which boards take the pieces, and **Use** puts the grid there. When a solve finds no assembly, the Solver offers **Try every placement**.
- **Tray borders for sliding puzzles.** Select a sliding puzzle's board and turn on **Show tray border** in the new **Tray border** section of the Shapes tab to draw the tray round its floor, as a real tray stands round its pieces. Choose **Rounded** or **Sharp** corners, a color or a picture of its own, a **Smooth**, **Textured** or **Wood grain** finish, and a **Thin** rim or a **Thick** one of 1 to 10 cells. The border shows in the 3D views, the Puzzle tab's trays, the Solver and the Play tab, and is saved in the puzzle file.
- **More than one picture on a piece, placed by hand.** **Apply image**'s new **Manual** fit shows the whole picture over the shape: drag its corners to size it, its sides to stretch it and its middle to move it, smaller than the shape or partly off it. **Additional image…** lays more pictures on top, and dragging their tiles changes which lies on top. **Snap to grid** pulls the picture's edges onto the cells' lines as you drag (hold `Alt` to place it freely). The dialog now fits the window as you resize it, with its notes in a **Help** box beside **Fit**.
- **Much faster preparation on large boards of variable cells.** When the pieces fill every cell, ShapeLogic now knows no variable cell can stay empty, so **Optimize** removes the placements that can't fit far sooner: a 65 by 65 tray of nine rectangles takes seconds, not 12 minutes. While a solve prepares, **Details** shows how far it is: the placements found for each piece, then Optimize's sweep over the cells and its passes over the placements, with what each has checked, what it has removed and about how long that pass has left.
- **A sliding search tells what it is doing between moves.** Deep in a big sliding solve, the search can spend minutes between moves merging what it found, writing to disk or saving. **Details**, the **Performance Analysis** and the live preview now say which, with how far it has got and the time it has taken, instead of standing still.
- **Each problem keeps its own saved search.** Two problems alike in every cell, such as the boards of the 1 to 8 Heart puzzle, now each keep their own paused search, and **Manage Cache and Autosave Files** names the right one. **File ▸ Save** while a solve is still preparing waits for it and says so, and **Abort** then takes effect at once.

Many small bug fixes and improvements.

## [ShapeLogic v2.0](https://github.com/shapelogicxyz/shapelogic/releases/tag/v2.0) (21 November 2026)

### What's new

- **Play: sliding and stacking puzzles by hand.** A new **Play** tab (`Ctrl+4`, `⌘4` on a Mac) appears beside Solver while a sliding or a stacking puzzle is open. Drag a sliding puzzle's pieces through the tray, or move a stacking puzzle's top discs from rod to rod by dragging or clicking, Panex boards included. Moves are counted the way the Solver counts them, so your total compares with the fewest it finds, and the board says **Solved!** when you reach the goal. Undo, Redo and Reset, a playback bar, moves exported to and imported from a `.slmoves` file, and the position saved as the problem's Start or Goal. **Show Goal Image** (the Goal picture on a stacking puzzle) opens the goal in a window of its own, to move and size as you like. Sliding pieces are drawn in 3D with rounded corners, or flat with **Simple Pieces**, and the goal's shadows and lines, the grid and the labels can each be hidden.
- **Pictures on sliding pieces and trays.** Put a picture on a sliding piece or on the tray, as on a printed tile puzzle: the image button beside the pencil in the Shapes tab's color area takes a PNG, JPEG, WebP or GIF file, cropped or stretched to the shape, with a preview. A piece's picture turns, flips and moves with it; a tray's lies on its floor, under the pieces. Pictures show in the grids, the 3D views and the Play tab, and are saved in the puzzle file.
- **A much more stable solver for huge searches.** Sliding searches that run into the disk are written compressed, so they take far less space, and a saved search with files of 2 GB or more now reads back (macOS refused to read such a file in one go, and the search was lost). A saved search is never deleted any more: when it can't be carried on, the solve pauses and says why, **Continue** tries again and **Solve** starts over. A search whose disk write fails is kept and reported as cut short, instead of "no solution". A paused solve carries on with the options it was started with, and while a continued search takes up its saved files the Solver says so, with the time; the **Performance Analysis** shows the move under way and the time it has left. Searches saved by v1.6 to v1.9 carry on, and are rewritten compressed as they go.
- **Know what is on the disk.** At start, a notice lists what the cache folder holds (paused and unfinished searches, leftover files) with **Manage Files**, **Delete All** and **Ignore**. A paused sliding solve whose saved search was deleted offers **Solve** in place of **Continue**, and saved searches are no longer deleted after a month untouched.
- **Log export.** **Export…** in the Log File Manager offers the last 100 lines or the whole log, and warnings and errors have a **View Logs** button.

Many small bug fixes and improvements.

## [ShapeLogic v1.9](https://github.com/shapelogicxyz/shapelogic/releases/tag/v1.9) (17 November 2026)

### What's new

- **A log of what happened.** **View ▸ Log File Manager…** shows the app's log, newest first: files opened and saved, solves started, paused, continued and aborted, how they ended, and the errors. **Pretty** shows it as a table, with the date, the time, the level (green, orange or red), the source and the event in columns of their own; **Raw** shows the lines as they are in the file. Search it as you type, each match highlighted, or show only the errors and warnings. **Export…** saves all of it as a text file to send with a report of a problem, and **Clear All Log Data…** deletes it. **Settings ▸ General ▸ Debug logging** adds the sliding search's step by step lines.
- **Bigger sliding boards on the fast search.** The fast sliding search now keeps the copies of a piece together and takes wider keys, so boards that stopped at the memory limit of the slower search now run on the fast one, with every core, the disk, both ends and the **Performance Analysis**. The command line tool has `--slide-packing` and `--slide-key-bits`.
- **A saved sliding search that can't be carried on starts cleanly.** When a paused sliding search cannot be read back (a damaged or missing file), nothing of it is kept. Before, part of it could stay, and the solve found a longer path than the shortest.

Many small bug fixes and improvements.

## [ShapeLogic v1.8.4](https://github.com/shapelogicxyz/shapelogic/releases/tag/v1.8.4) (15 November 2026)

### What's new in v1.8

- **Live preview of the search.** While a solve runs and no solution is chosen, the 3D view shows what the search is doing a few times a second: the arrangements a sliding or stacking search is looking at, or the pieces of a puzzle being taken apart. The **Live preview** switch is at the top of the Solver's **Search Options** and in **Settings ▸ Search Options**, and it can be switched while a solve runs.
- **Manage cache and autosave files.** **View ▸ Manage Cache and Autosave Files…** lists what paused sliding and stacking solves, the crash recovery copy and unfinished searches have left on the disk, each named after its puzzle and problem, with its size, dates and files. Select one to see its details, or delete it to free the space.
- **Abort and Reset.** While a solve runs or is paused, the last button is **Abort**: it throws the solve away, a paused solve opened from a file included. Once a solve is over it is **Reset**, which clears the problem's results, and **Undo** brings them back.
- **Searches share their memory.** Sliding and stacking searches that run at the same time now share the **Search memory** instead of each taking all of it. The **Search memory** slider moves in 2 GB steps and warns when it is set above three quarters of the computer's memory.
- **Clearer pausing.** While a solve pauses, **Activity** says *Pausing the search* and **Details** says what it is waiting for, such as a sliding search finishing its level or saving it to disk. A sliding solve no longer sits at 99.9% while its last start is searched.
- **Crash recovery for sliding solves.** The crash recovery copy is now written while a sliding solve runs too: the search is paused for a moment, saved, and carried on.
- **When the cache folder can't be written.** A sliding or stacking solve whose cache folder can't be written (a drive that is gone, a folder without permission) pauses before it starts and asks: **Choose Folder**, **Try Again** or **Abort Solve**.
- **The problems list says more.** On the Solver tab each problem shows its solve's state, or what its finished solve found.
- **Work while solving.** Problems can be added or copied while a solve runs, and the solve carries on.
- **Sliding puzzles.** **Clear Start position board** and **Clear Goal position board** empty a board in one click, and the piece cards show how many of each piece there are.

Many small bug fixes and improvements.

### v1.8.1 (13 November 2026)

- **Optimized paths for boards of blocks.** On a sliding board that divides into a grid of cells that its blocks fill, such as an 18 by 18 board of 6 by 6 blocks, the pieces can now stop only on that grid: blocks on its lines, smaller pieces where they fit in a block's hole or where they start or end. A board that took hours can take seconds. **Solve** asks first whenever a board fits such a grid, with **Use Optimized Paths** and **Full Search**, or the new **Automatically use optimized paths** search option uses the grid every time. The path found may have more moves than the fewest, and "no solution" proves nothing, so a result found this way is marked *(optimized)* and offers **Full Search**. The command line tool has `--optimized-paths`.
- **Small pieces searched once per cell.** With optimized paths and **Allow Nested Slides**, a small piece that can reach every place it could stop in an empty cell of the grid counts as one arrangement, not one for each place, and it is put in the right place once a block arrives over it. The same fewest moves are found in about a third of the arrangements and in about half the time.
- **Performance Analysis.** While a sliding solve runs or is paused and no solution has been found yet, a box under the solutions list times each move deep the search goes, shows how much longer each move takes than the one before, and estimates every fifth move ahead up to 100 moves deep. A paused solve keeps the times, in the puzzle file too.
- **Paused sliding solves carry on cleanly.** A sliding solve with nested slides that was paused and carried on no longer searches part of its earlier moves again, and a solved problem no longer leaves a saved search behind in **Manage Cache and Autosave Files**.

### v1.8.2 (13 November 2026)

- **Nested slides searched from both ends.** A sliding solve with **Allow Nested Slides** now searches back from the goal as well as forward from the start, until the two meet, whenever every piece has a goal position. Each end goes only half as deep, which is a small part of the arrangements: a board that took two and a half hours takes 19 seconds, and one that was never solved takes 9. Copies of a piece that each have a goal are searched from both ends too, with or without nested slides.
- **Bigger boards of blocks on the fast search.** With optimized paths the search now counts only the places a piece can stop on the grid, so larger boards now run in the fast search, which uses every core and the disk and shows the moves deep and the **Performance Analysis**. The search often needs about half the memory.
- **Continue on a solve paused in an earlier version.** A solve with nested slides and optimized paths that was paused in v1.8.1 or earlier can only be carried on from the start alone. **Continue** asks first: **Solve Again** searches from both ends, which is far faster, and **Continue** carries the saved search on, which is only worth it when it has already run for a long time and is likely close to its end. A solve paused in this version carries on at full speed with no question.
- **Solve after a pause starts afresh.** **Solve** on a paused sliding solve now throws the saved search away, as the guide says, instead of carrying it on.
- **Pieces in the shapes' order.** On the Puzzle tab, **In this puzzle** lists a problem's pieces in the same order as **All pieces**, as tiles, in the table and in the 3D view. **Move earlier**, **Move later** and dragging one tile onto another are gone, as the order now follows the shapes.
- **Switch problems from the collapsed card.** When the Puzzle tab's problems card is collapsed, or in **Focus 2D editor** on a sliding puzzle, it becomes a narrow strip with a chip for each problem and a **+** for a new one.

### v1.8.3 (15 November 2026)

- **Crash recovery no longer holds up a long sliding search.** The crash recovery copy of a sliding solve is now written at the end of the level the search is on, so nothing is searched twice. Before, each copy paused the search in the middle of its level and the level was searched again; once a level took longer than a few minutes, every copy threw it away and a deep search stopped getting any further. A search paused in v1.8.2 carries on in this version from where it stopped.
- **Save while a sliding solve runs.** **File ▸ Save** no longer says *A save is under way already* while the crash recovery copy waits for the end of a level: it saves at once, and the search carries on.
- **One solve of a problem at a time.** A sliding problem, or a stacking problem solved by the Panex search, keeps its search in the cache folder under the problem's name. Solving the same problem in two windows at once, or in the app and `shapelogic_cli`, made the two searches overwrite each other's files and could crash one of them. Now the second **Solve** or **Continue** does nothing and the status bar says *another solve of this problem is under way*; pause the first solve or let it finish, then try again.
- **Performance Analysis past 100 moves.** The estimates now always show the next eleven rows, every fifth move from the next multiple of five (58 moves deep shows 60 to 110), instead of stopping at 100 moves deep.
- **Finer disk space settings.** The **Disk space** sliders in **Settings** move in 25 GB steps up to 1 TB, then 100 GB steps to 2 TB and 500 GB steps to 5 TB, with tick marks under them.

### v1.8.4 (15 November 2026)

- **Several windows.** **File ▸ New Window** (`Shift+Ctrl+N`, `Shift+⌘N` on a Mac) opens another window with its own puzzle, its own solver and its own undo, so you can edit one puzzle while another solves. On Windows, Shift-clicking ShapeLogic on the taskbar or starting it again opens a new window too, and the new **Window** menu lists the open windows. Each window keeps its own crash recovery copy; after a crash, each copy is offered in one window. **Settings** apply to every window, and a quit asks about each window's unsaved changes in turn.
- **The same file in two windows.** The first window to open a puzzle file owns it. Opened in a second window, it shows **(read-only)** after its name: you can edit and solve there, but **Save** works as **Save As** with a new name, so the two windows never overwrite each other's work.
- **Faster take-apart.** Puzzles are taken apart faster: the moves of the pieces are worked out with the processor's vector instructions, and once the assembly search is finished or waiting, every thread takes assemblies apart. With `-d`, the command line tool takes several assemblies apart at once while the search goes on: one large puzzle that took 67 seconds now takes 11.
- **Piece names and labels in the Solver.** **Display ▸ Labels** on the Solver tab has **Show Piece Names** (S2) and **Show Piece Labels** (the label from the Shapes tab). Turn on both to see "S2 - label" on each piece.

## [ShapeLogic v1.7.2](https://github.com/shapelogicxyz/shapelogic/releases/tag/v1.7.2) (11 November 2026)

### What's new in v1.7

- **Two new grids: Hexagonal Prism and Cairo Prism.** **File ▸ New** makes puzzles from hexagonal prisms or from prisms on the Cairo pentagonal tiling, a space of any size. The solver assembles them and takes them apart, and the guide has a page for each.
- **Disassembly on more grids.** Rhombic, tetra-octa, hexagonal prism and Cairo prism puzzles are now taken apart as well as assembled. Only spheres are still assembled only.
- **Uniform bevels.** A new style in **Display** draws each piece as one solid with every edge bevelled to the same width, whatever its angle, on every grid but spheres. The STL export has **Uniform bevels** and **Bumpy** switches, off by default, and a large rhombic piece exports in a fraction of a second instead of about a minute.
- **Faster solving with many identical pieces.** The check that drops an assembly already found in another orientation now works on the solver's own rows, which makes puzzles with many pieces of one shape 4 to 6 times faster.
- **Every core busy to the end.** A thread that runs out of work takes over untried branches from a busy one, so the last part of a long solve no longer runs on a single core. A paused solve keeps its place and loses no work, on one thread too.
- **Crash recovery, always on.** While a solve runs, ShapeLogic keeps a rescue copy of the puzzle with its results and its place in the search, which the next start offers to reopen. It replaces **Autosave every 20 min**: your puzzle's file is never written unless you save it.
- **Search Options defaults.** **Settings ▸ Search Options** sets what the Solver's Search Options start at for a problem that has none of its own, including the solver type. Every setting now shows its default under its description.
- **Release notes in the update dialog.** When a new version is out, **Details** shows what is new in it.
- **Sliding puzzles.** Each piece's name is written on the Start and Goal grids, the piece previews under the trays grow to fill the space and keep their labels apart, and the rulers and the cursor's coordinates count from 1.
- **More in the guide.** Pages for the two new grids, crash recovery and setting the defaults, and the new ShapeLogic logo on the website.

Many small bug fixes and improvements.

### v1.7.1 (10 November 2026)

- **Choose the cache folder.** **Settings ▸ General ▸ Cache folder** sets where the solver keeps its cache data: what a sliding search writes to disk once it outgrows its memory, and the saved sliding and stacking searches, which can take a lot of disk space. **Choose Folder…** makes a ShapeLogic folder in the folder you pick and checks at once that it can write there. If the folder in use holds data, ShapeLogic says what it found and asks whether to move it to the new folder or delete it and start clean. **Use Default** goes back to the default folder.
- **One default cache folder.** Sliding and stacking searches now share ShapeLogic's application data folder by default: `~/Library/Application Support/ShapeLogic` on a Mac, `%LOCALAPPDATA%\ShapeLogic` on Windows and `~/.local/share/shapelogic` on Linux. Saved searches in the old places move there the first time ShapeLogic starts.

### v1.7.2 (11 November 2026)

- **Export several shapes to STL.** **File ▸ Export ▸ STL** picks the shapes in two lists side by side, **All shapes** and **To export**, with arrow buttons between them. One shape is saved to a file as before; several are saved a file each into a folder you choose. The **Bumpy** switch is now called **Unit Beveled**.
- **Puzzlecad export options.** **File ▸ Export ▸ Puzzlecad (OpenSCAD)** now asks what to write: **Pieces**, the shapes you pick in the same two lists, or **Problems**, a problem's pieces with every copy it has.
- **Puzzlecad for sliding puzzles.** Sliding puzzles now export to Puzzlecad, laid out for flat pieces: **Export Tray** adds the board as a Puzzlecad packing box, and **Add Tray Lip** puts a wall around it of the height you choose. The export is grayed out on grids other than Brick and Sliding.
- **Starts and goals per problem.** Problems that share a sliding board now each have their own starts and goals. A copied problem begins with the same ones and can be changed without touching the first. Editing a board keeps every problem's starts and goals in place and tells you which pieces lost one.

## [ShapeLogic v1.6](https://github.com/shapelogicxyz/shapelogic/releases/tag/v1.6) (1 November 2026)

### What's new

- **Problems on sliding puzzles work as on other puzzles.** You make, copy and delete a sliding puzzle's problems yourself and choose a board as each one's result. **Clone start position to goal position** (and back) copies a board's pieces from one side to the other.
- **Color restrictions on sliding puzzles.** A sliding puzzle's start and goal marks no longer use the cell colors, so restriction colors, the **Paint** tool and the color rules work as on every other grid. They limit where a free piece may start. Up to 255 pieces can have a start or goal (63 before). Files from earlier versions and from BurrTools convert as they open.
- **Pieces that can turn.** The new **Allow any orientation for unplaced pieces** option lets a sliding piece with no start or goal be placed in any quarter turn, and **Include mirrored orientations** lets it be placed mirrored too. A piece never turns as it slides. The command line tool has `--any-orientation` and `--mirrored-orientations`.
- **Bigger sliding searches.** The Sliding Puzzle Solver keeps its memory use level and writes the rest to disk, so the free disk space is what limits it. When the goal is a single arrangement it also searches back from the goal. As the disk fills, it keeps fewer of the older moves and works out the missing ones again at the end.
- **Pause and carry on a sliding search.** **Pause** saves the search under way and **Continue** carries it on. A search that fills its disk space is saved too and the solve pauses: give it more **Sliding disk space**, or free some disk, and press **Continue**. It always stops while at least 100 MB and the room to save itself are still free.
- **Clearer messages.** The Puzzle tab's fit summary no longer warns that pieces can't reach a sliding board, and stacking messages show large numbers with thousands separators.
- **More in the guide.** New pages on the testing suites and on setting environment variables for the code base, the command line tool's sliding options, and wider pages on large windows. The website has a research section with the golden rhombus puzzles and the Panex solver white paper.

Many small bug fixes and improvements.

## [ShapeLogic v1.5](https://github.com/shapelogicxyz/shapelogic/releases/tag/v1.5) (29 October 2026)

### What's new

- **Keep the assemblies that don't come apart.** The new **Always show Assemblies** search option keeps every assembly the solver finds, even when it can't be taken apart, and lists them after the disassemblies. The solutions list now says what it holds: **Disassemblies**, **Assemblies** or **Solutions**, with a heading for each group.
- **An Export menu on the Solver tab.** The Solutions card's **Export ▾** menu exports the shown solution's pieces as STL, and has everything in **File ▸ Export** too: Puzzlecad, images, STL and the solution animation.
- **Clear a problem's result.** The **Change…** menu on the Puzzle tab ends with **Clear Result**, which leaves the problem without a result. It can be undone.
- **A Boards list for sliding puzzles.** On the Shapes tab, a sliding puzzle's boards have their own **Boards** list above the shapes, with the **+ New Board** button.
- **Start and goal side by side.** **Focus 2D editor** on a sliding puzzle's Puzzle tab shows the Start and Goal boards side by side. The focus stays on as you move between the Shapes and Puzzle tabs. On the Shapes tab, the editor's tools sit in one strip above the grid, so the grid gets all the room. A tip suggests the focus on large grids.
- **Smoother turning.** **Free Spin** turns the 3D view smoothly with the mouse and no longer jumps back when you drag past the edge. Outside the circle it rolls and tilts the view. The STL preview turns the same way.
- **A new top bar.** The top bar grows and shrinks with the font size and density, and the puzzle's name has more room. The new **Top bar theme** setting chooses **Colorful**, with the axis colors behind the ShapeLogic name and on the tabs, or **Boring**, a plain bar.
- **Easier to read.** The text is a size larger by default (**Medium**), the side cards grow with a wide window by default, and the right card is a little wider. In **Compact** density, the pieces in **In this puzzle** take one line each.

Many small bug fixes and improvements.

## [ShapeLogic v1.4](https://github.com/shapelogicxyz/shapelogic/releases/tag/v1.4) (28 October 2026)

### What's new

- **One sliding puzzle solver.** Sliding puzzles now have a single solver, the **Sliding Puzzle Solver**. It has no limit on the positions it looks at, so it always finds the fewest moves or proves there is no solution, and it uses every core. The Fast and Deep solvers, which stopped at 250,000 and 1,000,000 positions, are gone. Puzzles saved with them open as before.
- **Several copies of a sliding piece.** When a puzzle uses more than one copy of a piece, each copy can have its own start and goal. A copy without a start can start anywhere, and one without a goal can end anywhere.
- **Boards and pieces side by side.** On a sliding puzzle's **Puzzle** tab, the **START** and **GOAL** boards sit at the top of the 3D view and the pieces are shown under them. Starts and goals are placed on the new **Start and goal** card.
- **Clearer piece previews.** On the **Puzzle** tab the pieces are larger and closer together, the result sits larger at the top, and the columns fit the shape of the window. Zooming makes every piece larger or smaller where it stands.
- **Board colors that follow the theme.** Sliding boards are dark gray in the Light theme and light gray in the Dark theme, and change when you switch. **Settings ▸ Grid editor** sets the color for each theme. A board you color yourself keeps its color.
- **New look settings.** **Settings ▸ General** adds **Font size** (Small, Medium or Large), **Main tab bar location** (the Shapes, Puzzle and Solver tabs in the top bar, or down the left side), **Compact** density, and sidebar widths that are fixed or grow with the window. **View ▸ Color Theme** switches between Light, Dark and System.
- **Memory and disk for big searches.** **Settings ▸ Solver** sets how much memory and disk space a sliding or stacking search may use, so a large search can go further.
- **Easier editing.** The voxel editor can show the layer below (or above) faintly under the one you edit. **+ New Piece** and **+ New Board** take the size of the last piece or board.
- **About ShapeLogic** shows what ShapeLogic is built with, who makes it, and how to get in touch.

Many small bug fixes and improvements.

## [ShapeLogic v1.3.1](https://github.com/shapelogicxyz/shapelogic/releases/tag/v1.3.1) (26 October 2026)

### What's new in v1.3

- **Tidier sliding puzzles.** Boards (start/goal positions) now always stay at the top of the shapes list and are labeled **B1**, **B2** and so on. The pieces below them are **S1**, **S2** and so on. When you delete or move a board, the others are numbered again, so there are no gaps.
- **Name your boards.** A board shows **(START/GOAL 1)** until you rename it, and the new name also shows in the Puzzle tab's problems list. Boards no longer appear in **All pieces** and can't be added to a puzzle as pieces.
- **New Settings pages.** A **Grid editor** page holds **Grid plane** and a new **New shape size** setting (4 × 4 × 4 unless you change it). **Performance** is now called **Solver** and adds a **Default solver type**, Complete or Fast.
- **Quicker new shapes.** **+ New** makes the new shape the same size as the one you have selected.
- **Piece names in the Solver.** The **Piece display** chips show each piece's name, as in **S2 - my piece**. **Compact** switches back to labels only. You can also draw each piece's label on it in the 3D view.
- **Easier voxel editing.** You can type a size straight into the X, Y and Z boxes. The **XZ** grid now has X 0, Z 0 at the top left. Hovering over a voxel always highlights it in the 3D view, even when a click would not change it.
- **Simpler view settings.** **Z axis direction** now offers **Z Toward** and **Z Up**. **Rotation method** offers **Free Spin** and **Top Up**.
- **Enable High Memory is on by default** for sliding and stacking puzzles.
- **File dialogs remember where you were.** Open and Save start in the folder you used last, even after a restart.

Many small bug fixes and improvements.

### v1.3.1 (26 October 2026)

- **Update notifications.** ShapeLogic now checks for a newer version when it starts and tells you when one is out, with a link to download it. **Check for Updates…** (in the **Help** menu, or the **ShapeLogic** menu on macOS) checks at any time. You can turn off the check at startup in **Settings ▸ General**.
- **Time used counts the whole solve.** When you continue a solve, also after quitting or loading a paused solver state, **Time used** carries on from the time already spent instead of starting again at zero. Times are now shown in words, such as **5.5 minutes** or **2 hours**. **Time left** says **unknown** until the solver can estimate it.
- **A new shape size for sliding puzzles.** **Settings ▸ Grid editor ▸ New shape size** now has separate sizes for **Normal Burrs** (4 × 4 × 4) and **Sliding** (6 × 6 × 1).
- **The right version number.** **About ShapeLogic** now shows the version you installed.

## [ShapeLogic v1.2](https://github.com/shapelogicxyz/shapelogic/releases/tag/v1.2) (24 October 2026)

### What's new

- **Vertical moves are now an option for sliding puzzles.** On a tray with more than one layer, pieces now stay in their own layer unless you turn on **Allow Vertical Moves** in the Solver tab. Most multi-layer puzzles now solve much faster. Turn the option on for puzzles where a piece must be lifted over the others.
- **Easier 3D editing.** In 3D edit mode, clicking different parts of a voxel's face adds, changes or deletes it, and you can start drawing an empty shape right in the 3D view.
- **Piece weights are in the Puzzle tab.** The W− and W+ buttons are now in the Groups table, next to each piece.
- **New guide pages.** A new Piece Weights page, and a Code Base section for developers.

Many small bug fixes and improvements.

## [ShapeLogic v1.1](https://github.com/shapelogicxyz/shapelogic/releases/tag/v1.1) (23 October 2026)

These are the changes since the v1.0 release (19 October 2026).

### Highlights

- **Sliding puzzles can have more than one layer.** Pieces and trays are no longer flattened to a single layer, and pieces can move up and down as well as sideways.
- **A reworked color area in the voxel editor.** It has clear labels, direct buttons, a built-in color picker and a palette that holds many colors.

### New features

#### Sliding puzzles with several layers

- Sliding shapes keep their layers when a file is opened. Before, a sliding shape with more than one layer was made flat on open, which left the document with unsaved changes and showed a notice.
- The **Z** size stepper and the tools that add layers now work on sliding puzzles, for both pieces and Start/Goal shapes (trays).
- **New Start/Goal Positions** takes the full X, Y and Z size of the selected shape, or 6 by 6 by 1 if no shape is selected.
- A piece's start or goal covers every cell of the piece in every layer. To place a piece, show a layer of the tray. The outline under the mouse is the piece's slice on that layer, and the piece sits as low as it can while still fitting.
- On a tray with more than one layer, pieces can move up and down as well as in the four flat directions. This lets a piece be lifted out of a box, carried over the other pieces and put down somewhere else. Solution routes and the player follow these vertical moves.
- Puzzles with one-layer trays are searched and solved exactly as before, so their answers do not change. Pieces still only slide, never turn, so a goal that needs a piece turned cannot be reached.

#### Voxel editor color area

- The large swatch is labeled **SHAPE COLOR** or **RESTRICTION COLOR**. A shape color also shows **Default** or **Custom**.
- The "…" menu is replaced by three buttons: **+** (add a color), a pencil (edit the color) and a trash can (remove the color).
- An in-app color picker edits the current color. For the shape's own color it has a **Restore Default** button.
- A new restriction color is picked to look as different as possible from the colors already in the puzzle. When you remove a color, the one before it becomes the drawing color.
- The palette sits on rows below the swatch, with the labels **C1**, **C2** and so on. It shows one row at a time, and up and down arrows step between rows once there are two or more.
- In the grid, a voxel with a restriction color is drawn in the shape's color, with a small box in the restriction color in its top-left corner.
- On sliding and stacking puzzles, which have no restriction colors, the area shows only the shape's color and the pencil.

### Improvements

- **The last shape can be deleted.** The Delete button and menu item are no longer disabled when only one shape is left.
- **Clearer Solver settings for spheres, rhombic and tetra-octa puzzles.** ShapeLogic cannot take apart puzzles on these grids. The Solver workspace now sets them to **Assemble Only** and grays out **Assemble and Disassemble**, **Just Levels** and **Check Rotations**. Before, you had to untick these options yourself.
- Larger icons in the shape rows and the color area.
- The settings icon is now drawn as a gear.

### Documentation and website

- The user guide is updated for these changes:
  - **Shapes tab**: a new *Shape and restriction colors* section replaces *Drawing color*.
  - **Sliding puzzles**: a new *Trays with more than one layer* section.
  - **Spheres**, **Rhombic**, **Tetra-octa** and **Puzzle types**: these pages now describe the Assemble Only setting.
  - **Color restrictions** and **Puzzle tab**: links and wording updated.
- The website's landing page has a News section with the v1.0 release announcement and a contact address.
- The online demo is rebuilt with the new color area and multi-layer sliding puzzles.

### For developers

- **Engine API (sliding).** `sliding.addStartGoal` takes a `size` of `[x, y]` or `[x, y, z]`. `sliding.place`, `sliding.preview` and the other `sliding.*` methods take a cell `at` of `[x, y]` or `[x, y, z]`, where `[x, y]` means layer 0. `sliding.preview` returns cells as `[x, y, z]`. The old `Cell2` and `Size2` types are replaced by `TrayCell` and `TraySize`. Callers that send two-element arrays keep working.
- **Engine API (shape).** `shape.resize` no longer refuses a Z size other than 1 on sliding puzzles.
- **Document notice.** Opening a file no longer produces the "flattened" notice for sliding shapes.
- **Design record.** Decision 0014 (sliding puzzles) has a new section, *Shapes of more than one layer*.
- **Tests.**
  - New unit and contract tests cover multi-layer trays and vertical moves, using the new fixture `slide_layers_blocks.xmpuzzle`.
  - End-to-end tests no longer depend on the host machine. The app under test runs in sRGB with scrollbars hidden, so screenshots no longer change with the display, a connected mouse or the scrollbar setting. The reference screenshots were recorded again.
  - Shape counts come from the engine instead of a fixed list.
  - Picking targets are chosen to be robust on curved surfaces.

## [ShapeLogic v1.0](https://github.com/shapelogicxyz/shapelogic/releases/tag/v1.0) (19 October 2026)

This is the first public release of **ShapeLogic**, a designer and solver for interlocking, burr, sliding and stacking puzzles.

ShapeLogic is a complete rewrite: a new solver core, a new interface and a new documentation site. We've worked on it for a long time and are very excited to finally share it.

### 🌐 Visit [shapelogic.xyz](https://shapelogic.xyz)

The ShapeLogic website has:

- **A live demo:** [try ShapeLogic in your browser](https://shapelogic.xyz/demo/) with nothing to install. It opens a solved puzzle so you can explore the app before you download it.
- **Detailed documentation:** a [full user guide](https://shapelogic.xyz/docs/) covering designing shapes, setting up puzzles, solving and playing back disassemblies.
- **Download links** to the latest release for every platform.

### A word about BurrTools

ShapeLogic grew out of [BurrTools](https://burrtools.sourceforge.net/) by Andreas Röver and contributors. Its algorithms are ported from BurrTools, and it reads and writes the same `.xmpuzzle` files. **ShapeLogic is not meant to replace BurrTools or draw its community away.** BurrTools is still in development and remains an excellent tool. ShapeLogic is another option: it handles many of the same puzzles and adds puzzle types and modes that BurrTools doesn't have. Use whichever suits the puzzle in front of you, or both.

### What's different

- **Built for the web from the start.** The interface is written in web technologies and runs in Electron. The old FLTK interface and its supporting code are gone. The result looks and behaves the same on macOS, Windows and Linux, and displays quickly and reliably on all kinds of screens.
- **A rebuilt solver core.** The core is modern C++23 and runs as a separate engine process, so the interface stays responsive while a solve runs. It has two solvers: **Complete** for exhaustive searches and **Fast** (Andrew Crowell's take-apart). Both have been tested and benchmarked heavily for solving speed.
- **More kinds of puzzles.** Besides interlocking and burr puzzles, ShapeLogic designs, solves and plays back **sliding puzzles** and **stacking and Panex puzzles**. Long Panex searches can be paused and resumed later.
- **Imports and exports.** Import PuzzleSolver3D and Puzzlecad files, export to Puzzlecad, export STL meshes for 3D printing on every grid, and convert cube-grid puzzles to the rhombic and tetra-octa grids.
- **A large new testing framework.** Hundreds of unit and contract tests, end-to-end tests of the app's interface, and a comparison harness that checks every solver's answers against the original on a corpus of 180 puzzles. This catches regressions early and lets us add features with confidence.
- **A new website and documentation site** at [shapelogic.xyz](https://shapelogic.xyz), with a full user guide and a live demo you can try in your browser.

### Feedback

This is a first release, and we'd love to hear from you. Bug reports, feature ideas and puzzles that trip up the solver are all welcome.

- Open an issue: https://github.com/shapelogicxyz/shapelogic/issues
- Email questions, issues or feedback to **shapelogic.xyz@gmail.com**
- Learn more, read the docs and try the demo at **https://shapelogic.xyz**

Thank you for trying ShapeLogic, and happy puzzling! 🧩
