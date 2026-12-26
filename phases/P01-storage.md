# P01: Storage, library and settings

**Runs:** in parallel. **Needs:** P00. **Module:** `storage`. **Owns:** `src/storage/`, `tests/storage/`

## Purpose

Make sure no work is ever lost. This is a top priority of the project. Also keeps the list of boards, the settings and the presets.

Implements `IAssetStore`, `IBoardSession`, `IBoardLibrary` and `ISettings`.

## Implementation

### 1. Board file (`.wboard`, SQLite)

```sql
PRAGMA application_id = 0x57424F44;   -- "WBOD"
PRAGMA user_version  = 1;             -- file format version
CREATE TABLE meta    (key TEXT PRIMARY KEY, value) WITHOUT ROWID;
CREATE TABLE objects (id BLOB PRIMARY KEY, type INTEGER NOT NULL, z BLOB NOT NULL,
                      x0 REAL, y0 REAL, x1 REAL, y1 REAL,
                      revision INTEGER NOT NULL, modified INTEGER NOT NULL,
                      payload BLOB NOT NULL) WITHOUT ROWID;
CREATE TABLE assets  (hash BLOB PRIMARY KEY, mime TEXT NOT NULL,
                      size INTEGER NOT NULL, data BLOB NOT NULL);
CREATE TABLE thumb   (id INTEGER PRIMARY KEY CHECK (id = 1), png BLOB);
```

- `meta` keys: `board_id`, `title`, `created`, `modified`, `style`, `pens`, `view`.
- `payload` comes from `encodeObject`.
- A newer `user_version` opens read-only with a message. Older files are backed up, then upgraded in one transaction.

### 2. Autosave
1. `BoardSession` listens to `Document::changed` and queues each change for a writer thread, which owns the only database connection.
2. The writer groups what arrives within 50 ms into one transaction. If an object changes twice in a group, only the last version is written.
3. `journal_mode=WAL`, `synchronous=FULL`, `locking_mode=EXCLUSIVE`.
4. `flush` waits for the queue. Closing folds the WAL into the main file, so one clean file remains.
5. If writing fails (disk full, drive removed): state becomes `Failing`, everything stays queued in memory, and saving is retried after 1, 2, 4, up to 30 seconds. `saveCopyTo` writes the complete board elsewhere.
6. Changes to title, pens and view are saved the same way. The view is written at most every 2 seconds.

### 3. Assets
- Stored once per SHA-256 hash. `put` with known content returns the existing hash.
- A 64 MB memory cache. Reading from any thread goes through a separate read queue to the writer thread.
- Unused assets are removed when the board closes, never earlier, because undo may still need them.

### 4. Backups and repair
- On the first opening each day, make a copy with `VACUUM INTO`. Keep three per board.
- Run `PRAGMA quick_check` on opening. If it fails, leave the file untouched, and return an error that names the newest good backup so the interface can offer it.

### 5. Library
- Default folder `Documents\Whiteboards`. If `portable.ini` lies beside the program, use `Data\Boards` beside it instead, and keep settings and backups in `Data\`.
- Reads only `meta` and `thumb` to list boards. A file watcher picks up outside changes.
- File names come from the title, cleaned for Windows, with a number added when needed. The board's identity is `board_id`, never the file name. A file copied in Explorer gets a new ID when both are found.
- `remove` hides the board at once and moves the file to the Recycle Bin after 8 seconds or on exit. `undoRemove` cancels that.
- `setFolder` copies each file, verifies it, and only then removes the original. If interrupted, no board is lost or duplicated in the list.

### 6. Settings and presets
- JSON written with `QSaveFile`. A damaged file is renamed and defaults are used.
- Backgrounds and pens have separate presets. Default background: white, no pattern. Default pens: one black normal pen, one grey pencil, one yellow highlighter.
- 1 to 10 pens per pen preset. There is always exactly one default preset of each kind, and it cannot be deleted.

## Gate
- [ ] Contract tests pass.
- [ ] A test process killed at 50 random moments while writing always leaves a file that opens, with every confirmed transaction.
- [ ] A simulated full disk loses nothing, and saving resumes by itself.
- [ ] A board opened by one copy of the app is refused by a second one with a clear message.
- [ ] Damaged and truncated files give an error and offer the backup.
- [ ] Moving the folder with 200 boards, interrupted halfway, loses nothing.
- [ ] A board with 10,000 strokes loads in under 1 second (Release).
- [ ] In portable mode, nothing is written outside `Data\`.
