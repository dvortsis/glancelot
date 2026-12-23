# XMP sidecar samples

Every file here is **written by hand** from the published XMP schema and the applications' documentation. None was saved by Lightroom, Capture One or darktable, and none describes a real photo or person. The name says whose form it imitates; `docs/handoff/C1A-HANDOFF.md` says which source each form comes from and what is unverified.

`tests/xmp_engine_tests.cpp` reads them, and they are the seeds of `tests/fuzz/xmp_fuzz.cpp`. `generate.py` doesn't make them. `.gitattributes` keeps their line endings, because the tests compare bytes. Real sidecars never go in this folder or anywhere in the repository.
