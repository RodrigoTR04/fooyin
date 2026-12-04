# About this fork

This fork adds listening history and statistics on top of [fooyin](https://github.com/fooyin/fooyin), plus some lyrics
improvements. It follows upstream by merging it, never by rebasing, so the fork's history stays intact.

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
  `ForkSchema::splitLegacyRevisions()` moves such databases to the new layout when they're opened.
- Put fork features in their own files (`playhistory/`, `statistics/`, ...) and keep edits to upstream files down to
  small hooks.
