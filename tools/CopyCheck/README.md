# CopyCheck

Finds the text and code that a change shares with a source it must not copy: middleware's headers and guides, or a mod
without a license. FO4-CommonLib and the bench are public, and what they say of the game's classes has to be their own
words. Run it before a commit that was written with such a source at hand.

```bash
py -3.13 tools/CopyCheck/copy_check.py <folder> --since <commit>          # what FO4-CommonLib gained since the commit
py -3.13 tools/CopyCheck/copy_check.py <folder> --bench-since <commit>    # what the bench gained, its docs too
py -3.13 tools/CopyCheck/copy_check.py <folder> --file <draft>            # a whole file; may be repeated
```

`<folder>` is the source, on your machine; more than one can be given. Its C++ files are read, and its `.txt` and `.md`
files: turn a PDF guide into text first. Uncommitted changes and files git doesn't know yet are checked too.

```text
$ py -3.13 tools/CopyCheck/copy_check.py theirs --file draft.h
1 shared runs of at least 6 words of a comment
  8 | draft.h | theirs.h | the solver keeps one manifold for each pair
0 shared runs of at least 14 tokens of code
1 files checked: read each run
```

Each line has the run's length, the file that has it, the source's file and the run. Exit 1 when there is any, 0 when
there is none, 2 when an input is missing or nothing was added.

## Traps

- **A run is for a person to judge.** Six words such as "the center of mass in the" are nobody's, and so is a `for`
  loop. Eight or more in a comment are hardly chance: write the sentence anew from what the exe shows.
- **It finds copies, not paraphrases.** A sentence with every third word changed passes.
- Names aren't checked by themselves: a class or member the exe names is the exe's.
- Comments are compared with comments and code with code, so commented-out code is compared as words.
- `--words` and `--tokens` set the shortest run. Below the defaults (6 and 14) nearly every run is chance.
