# Releasing

The files that ran on the board are the files published. So the version goes
into the firmware before the tag exists.

1. Actions > build > Run workflow, on the branch of the release, with the
   version, for example `v2.3-tspi1m.5`. It builds every board, and
   `scripts/features.py` checks the TaishanPi 1M image and writes
   `FEATURES.json`.
2. Test the `TAISHANPI-1M_EFI.img` of that run on a board.
3. Merge into `tspi1m-v2`. Put the tag on the commit that was built.
4. Publish the images of that run, each compressed with `gzip -n`, with
   `FEATURES.json`, `LICENSES.txt`, `THIRD_PARTY.md`, `OFL-1.1.txt` and
   `SHA256SUMS.txt`. The name `TAISHANPI-1M_EFI.img.gz` must stay: Maskrom
   Studio and EDK2 Webflash look for it.

Pushing a tag builds nothing: a second build would replace the tested files.
