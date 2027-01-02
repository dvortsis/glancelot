# C1A review, round 4: the XMP sidecar engine

- **Verdict after the fix: APPROVED**, PR 66 at `a24da39552e6de441f73bc0bae8c2d5411633531` and PR 68 at `d325a3e28a6ed72dddd0d13bcb8d3e64273ac24f`. See "Confirmation" at the end.
- **First verdict for PR 66: CHANGES REQUIRED** (two findings; the fixes are one line of code and three test rows)
- **PR 68:** it is PR 66's head plus the CI lines already approved, nothing else. Those lines stay approved. No status is posted, because its head carries PR 66's code.
- **Reviewed head, PR 66:** `74493f7055d9c64651b2236e861b0f8217a17af8`
- **Fix diff:** `879c4c2ad2141454d734b1195ffcca713678fcd6..74493f7055d9c64651b2236e861b0f8217a17af8`
- **Reviewed head, PR 68:** `b5e407979d4d8c331e55040bc94d68e3b893272e`
- **Date:** December 23, 2026. Fresh reviewer, local, Windows 11, MSVC 2022, Qt 6.8.3, Release. Other builds were running, so times are upper bounds.

Counting instead of trying is right, and the three findings of round 3 are closed. One of the sums is too small for one kind of attribute, so the promise can still be broken.

## Blocking

### R4-1. A photo reads as rejected although giving stars is refused: two counts of the namespaces in scope disagree

`src/app/xmp_engine.cpp:204`: `screen()` takes every attribute whose name starts with `xmlns` for a namespace, so also `xmlnsa1=""`. That is an ordinary attribute, and the parser accepts it as one. `placeHere()` (`:523`) counts only the namespaces the parser reports. `nearLimit()` (`:1075`) uses the second count to foresee what the first will say after the edit. Each attribute that the edit adds costs one comparison for every such name in scope, and that is missing from the reserve.

With 250 such attributes on `rdf:RDF`, one description with only `xmpDM:pick="-1"`, and `<a/>` as filler:

```
prefix 'xmlnsa' pick -1: 252 comparisons per filler, n=32908, inScope counted for the place 2
  HOLE (134443 bytes, 8355442 comparisons of 8388608)
  read: none flag=2 edit=none | stars=5 -> too-complex | none -> none | pick -> none
  rejected 191, hidden/refused 130, HOLES 2
small file (77891 bytes, 8378037 comparisons of 8388608)
  read: none flag=2 edit=none | stars=5 -> too-complex | none -> none | pick -> none
small: HOLES 2 of 60
```

`flag=2` is Reject and `edit=none` is `editRefusal`. "No flag" still works, and I found no rejection made by `rewrite` that is stuck this way: after one, the rating and the pick are there, so stars add nothing. No real sidecar looks like this. The window is about 500 comparisons wide. But it is the promise itself, in the same class as R3-1.

**Fix:** in `screen()`, `const bool declares = name == "xmlns" || name.startsWith("xmlns:");`. Then both counts mean the same, and such names no longer use up the budget. I built this in a copy: no hole near the limit, and none in 40 s of random documents with such names. (The larger file is then far from the limit, so only the small one was searched near it: 0 of 60.) As the test row, take the larger file: `xmlnsa0=''` to `xmlnsa249=''` on `rdf:RDF`, and 32777 times `<a/>` in the description. It has to read as rejected and take stars. Now it fails, with the fix it passes.

### R4-2. Two parts of the new count have no test that fails without them

Both protect stars given together with a pick, which the comment at `nearLimit()` names as an edit that ends a rejection. Stars alone and "no flag" don't depend on them. The code is right.

| Broken | Tests that fail | Rejected files on which stars with a pick are then refused |
|---|---|---|
| `:856`, namespaces of a second property in the same tag | **0** | 68 of 79, and 68 of 149 |
| `:483`, `inside` for the copies in `withPrefix` | **0** | 0 of 11, and 67 of 148 |
| shipped | | 0 of 11, and 0 of 81 |

In each pair, the first number is for a description without `xmp` and the second for one with it. I ran the five test functions that the round concerns, not the whole suite; by reading, no other one has a rejected file near this limit.

**Fix:** two rows, with the pick as an element that declares its own namespace (`<m:pick xmlns:m="...">-1</m:pick>`) and the comparisons just below the limit: one with `xmp` declared on the description and one without. My files had 200 more namespaces on the description and `<a/>` as filler.

## The questions of this round

**1. Is every limit counted?** By reading, for attributes, elements, several descriptions, repeated marks and the padding:

| Limit | Result |
|---|---|
| Size | Right. New attributes are built by the function that the edit uses, with their copied white space. Empty and short `good` are counted. The byte order mark is in the size. Padding never makes a file larger than before or than this sum |
| Attributes of a tag | Right, also when two properties go into the same tag |
| Comparisons | **Too small with names like `xmlnsa`: R4-1.** Otherwise exact |
| Text between tags | Right. Comments and CDATA are counted as `screen()` counts them. An element that stays behind a CR or `]` ends the run, in the edit too. Text behind the root element is bounded separately |
| Length of names | Right, in bytes, also for non-ASCII prefixes. A new prefix is always short |
| Elements, depth | Nothing is added: a rejected photo always has a description |
| Overflow | None possible: `inside` stays below about 2.2 million, the sums are 64-bit |
| Off by one | None found. Every comparison is "greater than", as in `screen()` and `walk()` |

**2. Random documents.** My program builds up to three descriptions, with the three namespaces on `rdf:RDF`, on any description or missing; marks as attributes and elements, repeated, with CDATA, `xml:lang`, comments, CR and `]` beside them; prefixes of up to 256 bytes, also non-ASCII, or already in use for something else; padding, and a byte order mark. HOLES: `read` says rejected, and stars or "no flag" fail. STUCK: the same after a rejection by `rewrite`. "verif" counts `verification-failed`.

```
seed 1404, attributes named xmlns...: no, 100000 ms
kind           docs   read reject hidden needless  HOLES  pickNo |   made  refus  STUCK |  verif plainlost
attributes     1162   1052    386     40        1      0       0 |    872    180      0 |      0         0
comparisons      28     28     11      1        0      0       0 |     25      3      0 |      0         0
plain          6339   6339   2619      0        0      0       0 |   6339      0      0 |      0         0
prefix         7729   5300   2175     20        0      0       0 |   4626    674      0 |      0         0
size              8      8      5      1        0      0       0 |      6      2      0 |      0         0
texts            66     58     25      2        0      0       0 |     52      6      0 |      0         0
```

A second run of 60 s with names like `xmlnsq1` found no hole either; the window of R4-1 is too narrow to hit by chance. Comparisons and size have few documents, because each takes long.

**3. Is the reserve tight?** Yes. `needless` above are files where all three edits would have worked: 1 of 64. None of the 6339 ordinary documents lost its rejection.

- The smallest file I found that is refused only because of the reserve has 2078 bytes: a rating of -1 and 254 attributes in that one tag. Stars and "no flag" would work, a pick would not (`too-many-attributes`). With 253 attributes it reads as rejected. The handoff says so.
- By size, a file 100 bytes below 8 MiB with only `xmp:Rating="-1"` is still rejected. At exactly the limit it is hidden, although stars and "no flag" would fit.
- 199,998 elements, 1000 masks with 2000 history entries, and 1500 masks with 8000 entries (3.4 MB, 56% of the comparisons) all read as rejected, and every edit works.

**4. Read times** are back to those of `ac7fef5`. Best times. The first run of the new engine was slower by up to a third, because of other builds; this is the second one.

| File | Size | `read`, `ac7fef5` | now | reject, `ac7fef5` | now |
|---|---|---|---|---|---|
| a few KB, rejected | 1.9 KB | 0.06 ms | 0.07 ms | 0.18 ms | 0.18 ms |
| 200 settings, 50 history, rejected | 17 KB | 0.44 ms | 0.44 ms | 1.23 ms | 1.23 ms |
| 235 settings, 50 history, rejected | 17 KB | 0.47 ms | 0.49 ms | 1.28 ms | 1.37 ms |
| 200 settings, 5000 history, 60 masks, rejected | 1.1 MB | 22 ms | 23 ms | 61 ms | 60 ms |
| 215 settings, 2000 history, 1000 masks, rejected | 1.5 MB | 39 ms | 40 ms | 103 ms | 107 ms |
| the same with 3 stars, not rejected | 1.5 MB | 39 ms | 41 ms | 104 ms | 111 ms |
| 199,998 elements, rejected | 5.0 MB | 432 ms | 398 ms | 1241 ms | 1218 ms |

**5. Tests.** The author's suite, unchanged: `Totals: 511 passed, 0 failed, 0 skipped, 0 blacklisted, 57079ms`. The configure step downloaded nothing.

Six mutations, against the five test functions concerned:

| Broken | Tests that fail |
|---|---|
| R3-3: what an edit adds isn't counted in the size | 4, among them the new row `size, 20 bytes of room` |
| R3-3: `sameStem` removed | 1, `saysWhenAListingCantTell` |
| attributes of a second property in the same tag | 2 |
| the name in what an empty `good` grows by | 1 |
| namespaces of a second property in the same tag | **0**, see R4-2 |
| `inside` only for the first description's own record | **0**, see R4-2 |

Both tests for R3-3 work. The sources were restored and matched the reviewed head.

## PR 68

`git diff 879c4c2 1199644` and `git diff 74493f7 b5e4079` are byte for byte the same: `.github/workflows/build.yml` and `cmake/SafetyTests.cmake`. The reviewed head of PR 66 is an ancestor of `b5e4079`. Nothing is open there except PR 66's fix.

## Unverified

- Real sidecars from Lightroom, Capture One or darktable.
- Linux, the full suite and the gate.
- The mutations in the handoff were not repeated, and the fuzz target was not run.
- The file with the 250 longest prefixes was not timed.
- The suggested fix was not run against the author's suite.

## Confirmation

**APPROVED.** Same reviewer, December 23, 2026, only the diff `74493f7055d9c64651b2236e861b0f8217a17af8..a24da39552e6de441f73bc0bae8c2d5411633531` (3 files, 72 lines added, 25 removed).

**Is it mechanical?** Yes, in my view. It goes further than the one line I proposed, because the counts are now handed over instead of made twice. But it only removes a second count: no limit, rule or edit changes, except that names like `xmlnsa` are no longer namespaces.

**R4-1, closed.**

- *The same document's counts?* Yes. Each pass has its own list, filled by `screen()` from the text that the same pass then parses, one entry for each start tag. The parser and the lexer have to agree on every tag, so entry n is element n. `rewrite` judges its result with the counts of the second pass, over the result itself.
- *Another pair that counts differently?* I found none. Attributes, namespaces in scope and weights have one source now. The formula for comparisons, the size of a text, and the bytes of the new attributes were shared already. The parser's own list of namespaces only serves to find prefixes.
- *My small file:* 77891 bytes, before and after:

```
74493f7: 8378037 comparisons of 8388608
  read: none flag=2 edit=none | stars=5 -> too-complex | none -> none | pick -> none | stars with pick -> too-complex
a24da39: 1254497 comparisons of 8388608
  read: none flag=2 edit=none | stars=5 -> none | none -> none | pick -> none | stars with pick -> none
```

This builds it, byte for byte:

```python
def names(count, prefix): return "".join(f" {prefix}{i}=''" for i in range(count))
rdf = 'xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"'
media = 'xmlns:xmpDM="http://ns.adobe.com/xmp/1.0/DynamicMedia/"'
document = ('<x:xmpmeta xmlns:x="adobe:ns:meta/"' + names(250, "xmlnsa") + "><rdf:RDF " + rdf + names(250, "xmlnsa")
            + '><rdf:Description rdf:about="" ' + media + ' xmpDM:pick="-1"' + names(240, "xmlnsa") + ">"
            + ("<a" + names(255, "b") + "/>") * 35 + "<a/>" * 167 + "</rdf:Description></rdf:RDF></x:xmpmeta>")
```

**R4-2, closed.** My two mutations again, against the same five test functions:

| Broken | Tests that fail |
|---|---|
| namespaces of a second property in the same tag | 2: `comparisons of names, two namespaces more` and `one namespace more` |
| `inside` for the copies in `withPrefix` | 1: `comparisons of names, one namespace more` |

The author's suite, unchanged: `Totals: 516 passed, 0 failed, 0 skipped, 0 blacklisted, 42426ms`. The sources were restored and matched the head. Nothing was downloaded.

**Random files.** Whatever reads as rejected could be lifted with stars and "no flag" (HOLES 0) and with stars and a pick (pickNo 0). The same holds for stars and "no flag" after every rejection by `rewrite` (STUCK 0).

```
seed 3404, attributes named xmlns...: no, 42778 ms
kind           docs   read reject hidden needless  HOLES  pickNo |   made  refus  STUCK |  verif plainlost
attributes      645    598    235     14        0      0       0 |    511     87      0 |      0         0
comparisons      23     23      8      0        0      0       0 |     21      2      0 |      0         0
plain          3898   3898   1608      0        0      0       0 |   3898      0      0 |      0         0
prefix         4730   3156   1234      9        0      0       0 |   2743    413      0 |      0         0
size              6      6      2      0        0      0       0 |      3      3      0 |      0         0
texts            53     39     10      1        1      0       0 |     35      4      0 |      0         0
seed 3405, attributes named xmlns...: yes, 40586 ms
kind           docs   read reject hidden needless  HOLES  pickNo |   made  refus  STUCK |  verif plainlost
attributes      782    709    270     27        0      0       0 |    586    123      0 |      0         0
comparisons      17     17      5      1        0      0       0 |     16      1      0 |      0         0
plain          4505   4505   1881      0        0      0       0 |   4505      0      0 |      0         0
prefix         5347   3685   1474     10        0      0       0 |   3228    457      0 |      0         0
size              6      6      2      0        0      0       0 |      6      0      0 |      0         0
texts            55     43     17      2        0      0       0 |     39      4      0 |      0         0
```

The author's remark that `good` without a pick can hide a rejection without need is right, and it is the safe side: it takes more than 1 MiB of text around it.

**Not blocking:** the comment "The limits and the hard refusals, before the XML parser sees anything" now stands above `declaresNamespace()` instead of `screen()` (`src/app/xmp_engine.cpp:144`).

**PR 68: APPROVED** at `d325a3e28a6ed72dddd0d13bcb8d3e64273ac24f`. `a24da39` is its ancestor, and `git diff a24da39 d325a3e` touches only `.github/workflows/build.yml` and `cmake/SafetyTests.cmake`. That diff is byte for byte the one approved before.

**Unverified:** read times were not measured again. The rest of "Unverified" above still holds, except the last line.
