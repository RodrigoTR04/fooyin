# About this fork

This fork adds listening history and statistics on top of [fooyin](https://github.com/fooyin/fooyin), a window to browse
the library as a wall of covers (**Library > Music Library**), plus some lyrics improvements. It follows upstream by
merging it, never by rebasing, so the fork's history stays intact.

## Pulling in upstream changes

```sh
git fetch upstream
git switch -c sync-upstream origin/master
git merge upstream/master
# resolve any conflicts, build, run the tests, then open a PR against master
```

Turning on `git config rerere.enabled true` makes git remember how a conflict was resolved and reuse that if it comes
up again.

## Keeping merges easy

- **Database schema:** `data/dbschema.xml` must stay identical to upstream. Tables and columns the fork adds go in
  `data/forkschema.xml`. It has its own version, stored under the `ForkSchema*` settings keys, and
  `ForkSchema::CurrentVersion` in `src/core/database/forkschema.h`. Upstream can then add revisions without
  conflicting with ours. Fork builds from before the split kept their revisions as 24 to 27 in `dbschema.xml`.
  `ForkSchema::prepareDatabase()` moves such databases to the new layout when they're opened. If an older build opens
  the database again afterwards, it raises the main version to 27 without changing anything. The next newer build
  restores the version it recorded. Even so, older builds don't know about upstream's schema changes, so back up
  `fooyin.db` before running one on a database a newer build has used.
- Put fork features in their own files (`playhistory/`, `statistics/`, `librarybrowser/`, ...) and keep edits to upstream
  files down to small hooks.

## The library browser

`src/gui/librarybrowser/` is a native version of the music-library web app and looks the same on purpose, so its sizes
and colours are written out instead of coming from the theme.

- `browserlibrary` groups fooyin's tracks into albums and artists and counts everything once, without touching files.
- `coverindex` reads artwork, cover colours and `.lrc` files in the background. The results are kept in
  `librarybrowser/` in the cache directory and are only read again for files or folders that have changed.
- `coverstore` holds covers scaled to the exact size they're drawn at.
- `browserpane` and the panes built on it draw only what's visible.

The type is [Archivo](https://github.com/Omnibus-Type/Archivo) (SIL Open Font License, see `data/fonts/OFL.txt`),
reduced to the weights and widths that are used.
